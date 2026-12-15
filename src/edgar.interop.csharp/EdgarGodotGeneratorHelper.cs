namespace Edgar.Interop.CSharp;

using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

using Edgar.Geometry;
using Edgar.GraphBasedGenerator.Common;
using Edgar.GraphBasedGenerator.Grid2D;
using static GlobalHelper;

public static unsafe class EdgarGodotGeneratorHelper
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int VisitItem(IntPtr item);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int VisitTemplate(IntPtr name, IntPtr lnk);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int VisitPoint(int x, int y);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int VisitSegment(int x1, int y1, int x2, int y2);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int VisitNode(IntPtr node, int layer, int isCorridor, int repeatMode);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int VisitEdge(IntPtr fromNode, IntPtr toNode);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int VisitTransformation(int transformation);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int FillRoom(IntPtr rooms, byte* name, int x, int y, int isCorridor,
        byte* template, int transformation, int* outline, int outlineSize, int doorCount,
        IntPtr* fromRooms, IntPtr* toRooms, int* lines);

    private sealed record GeneratorState(GraphBasedGeneratorGrid2D<string> Generator, HashSet<string> Rooms);

    [UnmanagedCallersOnly(EntryPoint = nameof(edgar_alloc_v2), CallConvs = new[] { typeof(CallConvCdecl) })]
    public static IntPtr edgar_alloc_v2(IntPtr nodes, IntPtr edges, IntPtr layers,
        int minimum_room_distance, int room_template_repeat_mode_default, int room_template_repeat_mode_override)
    {
        try
        {
            if (Callbacks == null || nodes == IntPtr.Zero || edges == IntPtr.Zero ||
                layers == IntPtr.Zero || minimum_room_distance < 0) return IntPtr.Zero;

            var state = CreateGenerator(nodes, edges, layers, minimum_room_distance,
                RepeatMode(room_template_repeat_mode_default), RepeatMode(room_template_repeat_mode_override));
            // Only the owning native generator may release this opaque handle.
            return GCHandle.ToIntPtr(GCHandle.Alloc(state, GCHandleType.Normal));
        }
        catch (Exception ex)
        {
            Report(ex);
            return IntPtr.Zero;
        }
    }

    private static RoomTemplateRepeatMode? RepeatMode(int value)
    {
        if (value == -1) return null;
        if (value < 0 || !Enum.IsDefined((RoomTemplateRepeatMode)value))
            throw new ArgumentOutOfRangeException(nameof(value), value, "Invalid repeat mode.");
        return (RoomTemplateRepeatMode)value;
    }

    private static string ReadName(IntPtr name)
    {
        var value = Marshal.PtrToStringUTF8(name);
        if (string.IsNullOrEmpty(value)) throw new ArgumentException("Missing name.");
        return value;
    }

    private static Func<RoomTemplateRepeatMode, RoomTemplateGrid2D> ReadTemplate(IntPtr name, IntPtr lnk)
    {
        // The native CharString is borrowed only until VisitTemplate returns.
        string templateName = ReadName(name);
        List<Vector2Int> points = [];
        Iterate<VisitPoint>(Callbacks->Boundary, lnk, (x, y) => Visit(() => points.Add(new(x, y))));
        var boundary = new PolygonGrid2D(points);

        List<DoorGrid2D> doors = [];
        Iterate<VisitItem>(Callbacks->Doors, lnk, door => Visit(() =>
        {
            Iterate<VisitSegment>(Callbacks->Door, door, (x1, y1, x2, y2) => Visit(() =>
                doors.Add(new(new(x1, y1), new(x2, y2)))));
        }));
        var manualDoors = new ManualDoorModeGrid2D(doors);

        List<TransformationGrid2D> transformations = null;
        Iterate<VisitTransformation>(Callbacks->Transformations, lnk, value => Visit(() =>
        {
            var transformation = (TransformationGrid2D)value;
            if (!Enum.IsDefined(transformation)) throw new ArgumentException("Invalid transformation.");
            transformations ??= [];
            transformations.Add(transformation);
        }));

        return mode => new RoomTemplateGrid2D(boundary, manualDoors, templateName,
            allowedTransformations: transformations, repeatMode: mode);
    }

    private static GeneratorState CreateGenerator(IntPtr nodes, IntPtr edges, IntPtr layers,
        int distance, RoomTemplateRepeatMode? defaultMode, RoomTemplateRepeatMode? overrideMode)
    {
        var level = new LevelDescriptionGrid2D<string> { MinimumRoomDistance = distance };
        var templates = new List<List<Func<RoomTemplateRepeatMode, RoomTemplateGrid2D>>>();
        Iterate<VisitItem>(Callbacks->Layers, layers, layer => Visit(() =>
        {
            var builders = new List<Func<RoomTemplateRepeatMode, RoomTemplateGrid2D>>();
            Iterate<VisitTemplate>(Callbacks->Layer, layer, (name, lnk) => Visit(() =>
                builders.Add(ReadTemplate(name, lnk))));
            templates.Add(builders);
        }));

        var rooms = new HashSet<string>(StringComparer.Ordinal);
        // Resolve the level fallback before comparing identities: inherited and explicit
        // NoRepeat must select the same instance of each template in this layer.
        var levelDefault = defaultMode ?? RoomTemplateRepeatMode.NoRepeat;
        var choicesByMode = new Dictionary<(int Layer, RoomTemplateRepeatMode Mode), RoomTemplateGrid2D[]>();
        Iterate<VisitNode>(Callbacks->Nodes, nodes, (node, layer, corridor, repeatMode) => Visit(() =>
        {
            string name = ReadName(node);
            if (!rooms.Add(name) || layer < 0 || layer >= templates.Count || templates[layer].Count == 0)
                throw new ArgumentException($"Invalid room or layer: {name}.");

            var nodeMode = RepeatMode(repeatMode);
            var mode = overrideMode ?? nodeMode ?? levelDefault;
            if (!choicesByMode.TryGetValue((layer, mode), out var choices))
            {
                choices = templates[layer].Select(build => build(mode)).ToArray();
                choicesByMode.Add((layer, mode), choices);
            }
            level.AddRoom(name, new RoomDescriptionGrid2D(corridor != 0, choices.ToList()));
        }));
        if (rooms.Count == 0) throw new ArgumentException("No rooms.");

        Iterate<VisitEdge>(Callbacks->Edges, edges, (from, to) => Visit(() =>
        {
            string source = ReadName(from);
            string target = ReadName(to);
            if (!rooms.Contains(source) || !rooms.Contains(target))
                throw new ArgumentException("Unknown edge endpoint.");
            level.AddConnection(source, target);
        }));
        return new GeneratorState(new GraphBasedGeneratorGrid2D<string>(level), rooms);
    }

    [UnmanagedCallersOnly(EntryPoint = nameof(edgar_inject_seed_v2), CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int edgar_inject_seed_v2(IntPtr handle, int seed)
    {
        try
        {
            if (handle == IntPtr.Zero || GCHandle.FromIntPtr(handle).Target is not GeneratorState state) return 0;
            state.Generator.InjectRandomGenerator(new(seed));
            return 1;
        }
        catch (Exception ex)
        {
            Report(ex);
            return 0;
        }
    }

    [UnmanagedCallersOnly(EntryPoint = nameof(edgar_generate_v2), CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int edgar_generate_v2(IntPtr handle, IntPtr rooms, IntPtr fill_room)
    {
        try
        {
            if (handle == IntPtr.Zero || rooms == IntPtr.Zero || fill_room == IntPtr.Zero ||
                GCHandle.FromIntPtr(handle).Target is not GeneratorState state) return 0;
            var fill = Marshal.GetDelegateForFunctionPointer<FillRoom>(fill_room);
            var layout = state.Generator.GenerateLayout();
            if (layout?.Rooms == null) return 0;

            var remaining = new HashSet<string>(state.Rooms, StringComparer.Ordinal);
            foreach (var room in layout.Rooms)
            {
                if (!remaining.Remove(room.Room) || string.IsNullOrEmpty(room.RoomTemplate?.Name) ||
                    room.Doors == null) return 0;

                var name = Encoding.UTF8.GetBytes(room.Room + '\0');
                var template = Encoding.UTF8.GetBytes(room.RoomTemplate.Name + '\0');
                var outline = room.Outline.GetPoints().SelectMany(p => new[] { p.X, p.Y }).ToArray();
                int count = room.Doors.Count;
                var from = new IntPtr[count];
                var to = new IntPtr[count];
                var lines = new int[checked(count * 4)];
                var pins = new GCHandle[count * 2];
                try
                {
                    for (int i = 0; i < count; ++i)
                    {
                        var door = room.Doors[i];
                        if (!state.Rooms.Contains(door.FromRoom) || !state.Rooms.Contains(door.ToRoom)) return 0;
                        from[i] = PinName(door.FromRoom, out pins[i * 2]);
                        to[i] = PinName(door.ToRoom, out pins[i * 2 + 1]);
                        lines[i * 4] = door.DoorLine.From.X;
                        lines[i * 4 + 1] = door.DoorLine.From.Y;
                        lines[i * 4 + 2] = door.DoorLine.To.X;
                        lines[i * 4 + 3] = door.DoorLine.To.Y;
                    }

                    fixed (byte* namePtr = name, templatePtr = template)
                    fixed (int* outlinePtr = outline, linePtr = lines)
                    fixed (IntPtr* fromPtr = from, toPtr = to)
                    {
                        if (fill(rooms, namePtr, room.Position.X, room.Position.Y, room.IsCorridor ? 1 : 0,
                            templatePtr, (int)room.Transformation, outlinePtr, outline.Length,
                            count, fromPtr, toPtr, linePtr) != 1) return 0;
                    }
                }
                finally
                {
                    for (int i = 0; i < pins.Length; ++i)
                        if (pins[i].IsAllocated) pins[i].Free();
                }
            }
            return remaining.Count == 0 ? 1 : 0;
        }
        catch (Exception ex)
        {
            Report(ex);
            return 0;
        }
    }

    private static IntPtr PinName(string name, out GCHandle pin)
    {
        pin = GCHandle.Alloc(Encoding.UTF8.GetBytes(name + '\0'), GCHandleType.Pinned);
        return pin.AddrOfPinnedObject();
    }
}
