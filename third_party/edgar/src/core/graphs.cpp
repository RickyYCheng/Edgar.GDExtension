// SPDX-License-Identifier: MIT
#include <edgar/graphs.h>
#include "matching.h"
#include <set>

namespace Edgar::detail {
using Pair = std::pair<int, int>;
using Path = std::vector<int>;

std::vector<Pair> MaximumMatching(int left, int right, const std::vector<Pair>& edges) {
    Matching matching(left, right, edges);
    std::vector<Pair> out;
    for (int u = 0; u < left; ++u)
        if (matching.partner[u] >= 0)
            out.emplace_back(u, matching.partner[u]);
    return out;
}

namespace {
Pair Key(int a, int b) {
    return std::minmax(a, b);
}
struct Segment {
    Path contacts;
    Path interior;
};

// A Demoucron embedding of a biconnected block. Grow from a single cycle by
// inserting one path in an admissible face of the most constrained segment.
struct Embedding {
    Adjacency adj;
    std::vector<bool> placed;
    std::set<Pair> drawn;
    Faces faces;

    Embedding(size_t n, const std::vector<Pair>& block) : adj(n), placed(n, false) {
        for (auto [a, b] : block) {
            adj[a].push_back(b);
            adj[b].push_back(a);
        }
    }
    void Draw(const Path& path) {
        for (int v : path)
            placed[v] = true;
        for (size_t i = 1; i < path.size(); ++i)
            drawn.insert(Key(path[i - 1], path[i]));
    }
    // Recover a path between two contacts using only an undrawn component.
    Path Join(int start, int goal, const Path& interior = {}) const {
        std::vector<bool> component(adj.size(), interior.empty());
        for (int v : interior)
            component[v] = true;
        // The first neighbor on the far side breaks ties for a segment.
        // The initial cycle instead takes the shortest detour around its first edge.
        int last = -1;
        if (!interior.empty()) {
            auto found = std::find_if(adj[goal].begin(), adj[goal].end(), [&](int v) { return component[v]; });
            if (found == adj[goal].end())
                throw std::logic_error("Missing segment attachment");
            last = *found;
        }
        Path queue{start}, parent(adj.size(), -1);
        parent[start] = start;
        for (size_t i = 0; i < queue.size(); ++i) {
            int u = queue[i];
            for (int v : adj[u]) {
                if (v == goal && u != start && (last < 0 || u == last)) {
                    Path p{goal};
                    for (; u != start; u = parent[u])
                        p.push_back(u);
                    p.push_back(start);
                    std::reverse(p.begin(), p.end());
                    return p;
                }
                if (component[v] && parent[v] < 0 && v != goal) {
                    queue.push_back(v);
                    parent[v] = u;
                }
            }
        }
        return {};
    }
    std::vector<Segment> Segments(const std::vector<Pair>& edges) const {
        std::vector<Segment> segments;
        std::vector<bool> seen = placed;
        // Use first appearance in the block, independent of the room IDs.
        // Components precede chords when both have the same number of choices.
        for (auto [a, b] : edges) {
            for (int v : {a, b}) {
                if (seen[v])
                    continue;
                Path component{v}, contacts;
                seen[v] = true;
                for (size_t i = 0; i < component.size(); ++i) {
                    for (int w : adj[component[i]]) {
                        if (placed[w])
                            AddDistinct(contacts, w);
                        else if (!seen[w]) {
                            component.push_back(w);
                            seen[w] = true;
                        }
                    }
                }
                if (contacts.size() < 2)
                    throw std::logic_error("Incomplete biconnected block");
                segments.push_back({std::move(contacts), std::move(component)});
            }
        }
        for (auto [a, b] : edges)
            if (placed[a] && placed[b] && !drawn.count(Key(a, b)))
                segments.push_back({{a, b}, {}});
        return segments;
    }
    void Split(size_t face, Path path) {
        auto& boundary = faces[face];
        size_t a = IndexOf(boundary, path.front()), b = IndexOf(boundary, path.back());
        if (a > b) {
            std::swap(a, b);
            std::reverse(path.begin(), path.end());
        }
        Path first = path, second(path.rbegin(), path.rend());
        for (size_t i = (b + 1) % boundary.size(); i != a; i = (i + 1) % boundary.size())
            first.push_back(boundary[i]);
        for (size_t i = (a + 1) % boundary.size(); i != b; i = (i + 1) % boundary.size())
            second.push_back(boundary[i]);
        boundary = std::move(first);
        faces.push_back(std::move(second));
        Draw(path);
    }
    bool Build(const std::vector<Pair>& edges) {
        auto [a, b] = edges.front();
        auto cycle = Join(a, b);
        if (cycle.empty())
            throw std::logic_error("Block has no cycle");
        Draw(cycle);
        drawn.insert(Key(a, b));
        faces.push_back(cycle);
        faces.emplace_back(cycle.rbegin(), cycle.rend());
        while (drawn.size() < edges.size()) {
            auto segments = Segments(edges);
            size_t bestCount = faces.size() + 1, chosen = 0;
            const Segment* best = nullptr;
            for (const auto& s : segments) {
                size_t count = 0, face = 0;
                for (size_t i = 0; i < faces.size(); ++i) {
                    if (std::all_of(s.contacts.begin(), s.contacts.end(),
                                    [&](int v) { return Contains(faces[i], v); })) {
                        if (!count)
                            face = i;
                        ++count;
                    }
                }
                if (!count)
                    return false;
                if (count < bestCount) {
                    bestCount = count;
                    chosen = face;
                    best = &s;
                }
            }
            if (!best)
                throw std::logic_error("Embedding made no progress");
            auto path = best->interior.empty() ? best->contacts
                                                : Join(best->contacts[0], best->contacts[1], best->interior);
            if (path.empty())
                throw std::logic_error("Segment is disconnected");
            Split(chosen, std::move(path));
        }
        return true;
    }
};

// DFS postorder is part of the seeded traversal. Keep the active path on the
// heap so an imported level with a long chain cannot exhaust the thread stack.
struct BlockSearch {
    const Adjacency& graph;
    Path order, low;
    int clock = 0;

    explicit BlockSearch(const Adjacency& source) : graph(source), order(source.size(), -1), low(source.size()) {}

    std::vector<std::vector<Pair>> Visit(int root) {
        struct Frame {
            int node;
            size_t next;
            size_t firstEdge;
        };
        std::vector<std::vector<Pair>> blocks;
        std::vector<Pair> edges;
        std::vector<Frame> path{{root, 0, 0}};
        order[root] = low[root] = clock++;
        while (!path.empty()) {
            auto& frame = path.back();
            int u = frame.node;
            int parent = path.size() > 1 ? path[path.size() - 2].node : -1;
            if (frame.next < graph[u].size()) {
                int v = graph[u][frame.next++];
                if (v == parent || v == u)
                    continue;
                if (order[v] < 0) {
                    order[v] = low[v] = clock++;
                    path.push_back({v, 0, edges.size()});
                    edges.emplace_back(u, v);
                } else if (order[v] < order[u]) {
                    edges.emplace_back(u, v);
                    low[u] = std::min(low[u], order[v]);
                }
                continue;
            }
            size_t first = frame.firstEdge;
            path.pop_back();
            if (parent < 0)
                continue;
            low[parent] = std::min(low[parent], low[u]);
            if (low[u] >= order[parent]) {
                blocks.emplace_back(edges.begin() + first, edges.end());
                std::reverse(blocks.back().begin(), blocks.back().end());
                edges.resize(first);
            }
        }
        return blocks;
    }
};
} // namespace

std::vector<Pair> Bridges(const Adjacency& graph) {
    std::vector<Pair> result;
    BlockSearch search(graph);
    for (int root = 0; root < int(graph.size()); ++root) {
        if (search.order[root] >= 0)
            continue;
        for (const auto& block : search.Visit(root))
            if (block.size() == 1)
                result.push_back(block.front());
    }
    return result;
}

bool PlanarFaces(const Adjacency& graph, Faces& faces) {
    faces.clear();
    BlockSearch search(graph);
    // Reverse Tarjan's block order so a child shares at most one vertex with
    // the current drawing. Splice its outer face at that articulation point.
    for (int root = 0; root < int(graph.size()); ++root) {
        if (search.order[root] >= 0)
            continue;
        auto blocks = search.Visit(root);
        if (blocks.empty()) {
            if (faces.empty())
                faces.emplace_back();
            faces.front().push_back(root);
        }
        for (auto it = blocks.rbegin(); it != blocks.rend(); ++it) {
            int articulation = it->back().first;
            Faces added;
            if (it->size() == 1) {
                added.push_back({articulation, it->front().second});
            } else {
                Embedding drawing(graph.size(), *it);
                if (!drawing.Build(*it))
                    return false;
                added = std::move(drawing.faces);
            }
            auto incident = [articulation](const Faces& walks) {
                size_t selected = Missing;
                for (size_t i = 0; i < walks.size(); ++i)
                    if (Contains(walks[i], articulation) &&
                        (selected == Missing || walks[i].size() > walks[selected].size()))
                        selected = i;
                return selected;
            };
            // Splice a closed excursion into the longest incident face, then
            // remove duplicates only after all descendants have been attached.
            const auto parent = incident(faces);
            if (parent != Missing) {
                auto& boundary = faces[parent];
                const auto index = incident(added);
                if (index == Missing)
                    throw std::logic_error("Missing incident face");
                auto child = added.begin() + index;
                auto pivot = std::find(child->begin(), child->end(), articulation);
                std::rotate(child->begin(), pivot + 1, child->end());
                auto at = std::find(boundary.begin(), boundary.end(), articulation);
                boundary.insert(at + 1, child->begin(), child->end());
                added.erase(child);
            }
            for (auto& walk : added)
                faces.push_back(std::move(walk));
        }
    }
    for (auto& walk : faces) {
        Path vertices;
        for (int v : walk)
            AddDistinct(vertices, v);
        walk = std::move(vertices);
    }
    return true;
}
} // namespace Edgar::detail
