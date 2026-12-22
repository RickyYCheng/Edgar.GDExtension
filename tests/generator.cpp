// SPDX-FileCopyrightText: 2026 RickyYCheng
// SPDX-License-Identifier: MIT

#include <edgar/edgar.h>

#include <iostream>

namespace {
using namespace Edgar;
using Generator = GraphBasedGeneratorGrid2D<int>;
using Level = LevelDescriptionGrid2D<int>;

void check(bool valid, const char *message) {
    if (!valid) {
        throw std::logic_error(message);
    }
}

RoomTemplateGrid2D passage(int width, DoorSocketPtr socket = {}) {
    const ManualDoorModeGrid2D doors({DoorGrid2D({0, 1}, {0, 2}, socket),
                                     DoorGrid2D({width, 1}, {width, 2}, socket)});
    return {PolygonGrid2D::GetRectangle(width, 3), doors, std::to_string(width),
            RoomTemplateRepeatMode::AllowRepeat, {TransformationGrid2D::Identity, TransformationGrid2D::MirrorY}};
}

// Acatato's topology and connection order from Edgar-DotNet. Templates are local to this test.
Level hallway(int count, const RoomDescriptionGrid2D &room, const RoomDescriptionGrid2D &corridor) {
    Level level;
    level.AddRoom(0, room);
    for (int i = 1; i < count; ++i) {
        level.AddRoom(i, room);
        level.AddRoom(100 + i, corridor);
        level.AddConnection(i - 1, 100 + i);
        level.AddConnection(i, 100 + i);
    }
    return level;
}

template <class Id>
OrthogonalLineGrid2D opening(const LayoutRoomGrid2D<Id> &room, const Id &neighbor) {
    for (const auto &door : room.Doors) {
        if (door.FromRoom == room.Room && door.ToRoom == neighbor) {
            return door.DoorLine + room.Position;
        }
    }
    throw std::logic_error("Missing door");
}

template <class Id>
void check_layout(const LevelDescriptionGrid2D<Id> &level, const LayoutGrid2D<Id> &layout) {
    const auto graph = level.GetGraph();
    check(layout.Rooms.size() == graph.Vertices.size(), "Incomplete layout");
    for (const auto &id : graph.Vertices) {
        const auto &room = layout.GetRoom(id);
        const auto &neighbors = graph.GetNeighbors(id);
        check(room.IsCorridor == level.GetRoomDescription(id).IsCorridor, "Wrong room kind");
        check(neighbors.size() == room.Doors.size(), "Wrong door count");
        for (const auto &neighbor : neighbors) {
            const auto &other = layout.GetRoom(neighbor);
            check(opening(room, neighbor) == opening(other, id).SwitchOrientation(), "Unpaired world doors");
        }
    }
}

// The same two input orders are exercised by the C# and GDScript kernels.
void check_grid_order() {
    using Edges = std::vector<std::pair<int, int>>;
    auto verify = [](const Edges &edges, const std::vector<std::vector<int>> &expected) {
        UndirectedAdjacencyListGraph<int> graph;
        for (int i = 0; i < 9; ++i)
            graph.AddVertex(i);
        for (auto [a, b] : edges)
            graph.AddEdge(a, b);
        const auto chains = BreadthFirstChainDecomposition<int>().GetChains(graph);
        check(chains.size() == expected.size(), "Grid chain count");
        for (size_t i = 0; i < chains.size(); ++i)
            check(chains[i].Nodes == expected[i], "Grid chain order");
    };
    verify({{0,1},{1,2},{0,3},{1,4},{2,5},{3,4},{4,5},{3,6},{4,7},{5,8},{6,7},{7,8}},
           {{5,4,7,8},{3,6},{1,0},{2}});
    verify({{8,7},{7,6},{8,5},{7,4},{6,3},{4,5},{3,4},{2,5},{1,4},{0,3},{1,2},{0,1}},
           {{0,3,4,1},{5,2},{6,7},{8}});
}

void check_long_path() {
    Edgar::detail::Adjacency graph(20001);
    for (int i = 1; i < int(graph.size()); ++i) {
        graph[i - 1].push_back(i);
        graph[i].push_back(i - 1);
    }
    check(Edgar::detail::Bridges(graph).size() == graph.size() - 1, "Bridges on a long path");
}

void check_reuse() {
    const auto level = hallway(10, {false, {passage(5), passage(7)}}, {true, {passage(2), passage(3)}});
    GraphBasedGeneratorConfiguration<int> config;
    config.UseSampleOrder = true;
    config.EarlyStopIfIterationsExceeded = 12000;
    Generator sync(level, config), sliced(level, config);
    sync.InjectRandomGenerator(INT32_MIN);
    sliced.InjectRandomGenerator(INT32_MIN);
    for (int i = 0; i < 100; ++i) {
        const auto reference = sync.GenerateLayout();
        check_layout(level, reference);
        sliced.BeginGeneration();
        GenerationStep<int> step;
        do {
            step = sliced.Step(1 + i % 13);
        } while (!step.Done);
        check(step.Run.Success && step.Run.Iterations == sync.IterationsCount, "Slice changed search");
        check_layout(level, step.Layout);
        for (const auto &a : reference.Rooms) {
            const auto &b = step.Layout.GetRoom(a.Room);
            check(a.RoomTemplate == b.RoomTemplate && a.Position == b.Position &&
                      a.Transformation == b.Transformation, "Slice changed placement");
            for (size_t j = 0; j < a.Doors.size(); ++j) {
                check(a.Doors[j].ToRoom == b.Doors[j].ToRoom && a.Doors[j].DoorLine == b.Doors[j].DoorLine,
                      "Slice changed doors");
            }
        }
    }
}

// Theo's value-type IDs require equality only. Neither field uniquely identifies a room.
struct Room {
    int id;
    std::string name;
    bool operator==(const Room &other) const { return id == other.id && name == other.name; }
};

void check_room_ids() {
    const Room a{7, "spawn"}, b{8, "spawn"}, c{7, "exit"};
    LevelDescriptionGrid2D<Room> level;
    const auto shape = passage(5);
    for (const auto &room : {a, b, c}) {
        level.AddRoom(room, {false, {shape}});
    }
    level.AddConnection(a, b);
    level.AddConnection(c, b);
    GraphBasedGeneratorGrid2D<Room> generator(level);
    generator.InjectRandomGenerator(42);
    for (int i = 0; i < 100; ++i) {
        check_layout(level, generator.GenerateLayout());
    }
}

struct Resolver : IDoorSocketResolver {
    mutable int calls = 0;
    bool AreCompatible(const DoorSocketPtr &, const DoorSocketPtr &) const override {
        ++calls;
        return true;
    }
};

int space_cost(int count) {
    const auto resolver = std::make_shared<Resolver>();
    GraphBasedGeneratorConfiguration<int> config;
    config.DoorSocketResolver = resolver;
    const auto level = hallway(count, {false, {passage(5)}}, {true, {passage(2)}});
    Generator generator(level, config);
    generator.InjectRandomGenerator(17);
    check_layout(level, generator.GenerateLayout());
    const auto calls = resolver->calls;
    for (int i = 0; i < 10; ++i) {
        check_layout(level, generator.GenerateLayout());
    }
    check(calls > 0 && calls == resolver->calls, "Recomputed cached geometry on reuse");
    return calls;
}

void check_spaces() {
    check(space_cost(2) == space_cost(10), "Identical corridor spaces cached per room ID");
    // A second, wider passage must still get its own placement space.
    const RoomDescriptionGrid2D room(false, {passage(5)});
    auto level = hallway(2, room, {true, {passage(2)}});
    level.AddRoom(2, room);
    level.AddRoom(102, {true, {passage(4)}});
    level.AddConnection(1, 102);
    level.AddConnection(102, 2);
    GraphBasedGeneratorConfiguration<int> config;
    config.EarlyStopIfIterationsExceeded = 1000;
    Generator generator(level, config);
    generator.InjectRandomGenerator(31);
    check_layout(level, generator.GenerateLayout());
}

void check_limits() {
    const auto level = hallway(2, {false, {passage(5)}}, {true, {passage(2)}});
    for (bool sampled : {false, true}) {
        for (int limit : {0, 1}) {
            GraphBasedGeneratorConfiguration<int> config;
            config.UseSampleOrder = sampled;
            config.EarlyStopIfIterationsExceeded = limit;
            Generator generator(level, config);
            generator.InjectRandomGenerator(1);
            generator.BeginGeneration();
            auto step = generator.Step(1);
            if (limit == 1) {
                check(!step.Done && step.Run.Iterations == 1, "First step exceeded budget");
                step = generator.Step(1);
            }
            check(step.Done && step.Run.Status == GenerationStatus::IterationLimit &&
                      step.Run.Iterations == limit + int(sampled), "Total iteration boundary changed");
        }
    }
}

void check_lifetime(bool sampled) {
    std::weak_ptr<const IDoorSocket> socket;
    std::weak_ptr<int> callback;
    {
        auto marker = std::make_shared<NamedDoorSocket>("shared");
        socket = marker;
        auto level = hallway(4, {false, {passage(5, marker)}}, {true, {passage(2, marker)}});
        GraphBasedGeneratorConfiguration<int> config;
        config.UseSampleOrder = sampled;
        Generator generator(level, config);
        generator.InjectRandomGenerator(19);
        auto start = [&](bool fail) {
            auto token = std::make_shared<int>(0);
            callback = token;
            generator.OnPerturbed = [token, fail](const auto &) {
                ++*token;
                if (fail) {
                    throw std::runtime_error("observer");
                }
            };
            generator.BeginGeneration();
            generator.OnPerturbed = {};
        };
        start(false);
        check(!generator.Step(1).Done && !callback.expired(), "Missing continuation");
        generator.CancelGeneration();
        check(callback.expired(), "Cancelled observer retained");
        start(true);
        try {
            generator.Step(INT32_MAX);
            throw std::logic_error("Observer did not run");
        } catch (const std::runtime_error &error) {
            check(std::string(error.what()) == "observer", "Unexpected observer failure");
        }
        check(callback.expired() && !generator.IsGenerating(), "Failed continuation retained");
        check_layout(level, generator.GenerateLayout());
        auto owners = marker.use_count();
        for (int i = 0; i < 100; ++i) {
            check_layout(level, generator.GenerateLayout());
            check(marker.use_count() == owners, "Finished layout retained");
        }
        start(false);
        check(!generator.Step(1).Done, "Expected to abandon a paused generator");
    }
    check(socket.expired() && callback.expired(), "Abandoned generator retained resources");
}
} // namespace

int main() {
    try {
        check_grid_order();
        check_long_path();
        check_reuse();
        check_room_ids();
        check_lifetime(false);
        check_lifetime(true);
        check_limits();
        check_spaces();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Generator passed repeated corridor, value ID, seed stream and lifetime checks.\n";
}
