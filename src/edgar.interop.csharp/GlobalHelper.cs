namespace Edgar.Interop.CSharp;

using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

// Borrowed from the extension between scene initialization and termination.
[StructLayout(LayoutKind.Sequential)]
internal unsafe struct NativeCallbacks
{
    public delegate* unmanaged[Cdecl]<byte*, void> Print;
    public delegate* unmanaged[Cdecl]<IntPtr, IntPtr, int> Layers;
    public delegate* unmanaged[Cdecl]<IntPtr, IntPtr, int> Layer;
    public delegate* unmanaged[Cdecl]<IntPtr, IntPtr, int> Boundary;
    public delegate* unmanaged[Cdecl]<IntPtr, IntPtr, int> Doors;
    public delegate* unmanaged[Cdecl]<IntPtr, IntPtr, int> Door;
    public delegate* unmanaged[Cdecl]<IntPtr, IntPtr, int> Nodes;
    public delegate* unmanaged[Cdecl]<IntPtr, IntPtr, int> Edges;
    public delegate* unmanaged[Cdecl]<IntPtr, IntPtr, int> Transformations;
}

public static unsafe class GlobalHelper
{
    internal static NativeCallbacks* Callbacks { get; private set; }

    [UnmanagedCallersOnly(EntryPoint = nameof(edgar_set_callbacks_v2), CallConvs = new[] { typeof(CallConvCdecl) })]
    public static void edgar_set_callbacks_v2(IntPtr callbacks) => Callbacks = (NativeCallbacks*)callbacks;

    [UnmanagedCallersOnly(EntryPoint = nameof(edgar_free_v2), CallConvs = new[] { typeof(CallConvCdecl) })]
    public static void edgar_free_v2(IntPtr handle)
    {
        try
        {
            if (handle != IntPtr.Zero) GCHandle.FromIntPtr(handle).Free();
        }
        catch (Exception ex)
        {
            Report(ex);
        }
    }

    internal static void Iterate<T>(delegate* unmanaged[Cdecl]<IntPtr, IntPtr, int> iterate,
        IntPtr source, T visitor) where T : Delegate
    {
        try
        {
            if (iterate == null || source == IntPtr.Zero ||
                iterate(source, Marshal.GetFunctionPointerForDelegate(visitor)) != 1)
                throw new ArgumentException($"Failed to read {typeof(T).Name}.");
        }
        finally
        {
            GC.KeepAlive(visitor);
        }
    }

    // Reverse callbacks must return a status before an exception can reach C++.
    internal static int Visit(Action action)
    {
        try
        {
            action();
            return 1;
        }
        catch (Exception ex)
        {
            Report(ex);
            return 0;
        }
    }

    internal static void Report(Exception error)
    {
        try
        {
            if (Callbacks == null || Callbacks->Print == null) return;
            fixed (byte* message = Encoding.UTF8.GetBytes($"[Edgar.GDExtension] {error.Message}\0"))
                Callbacks->Print(message);
        }
        catch (Exception)
        {
            // Diagnostics must not throw across an unmanaged boundary either.
        }
    }
}
