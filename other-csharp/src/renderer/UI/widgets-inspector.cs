using OtherCsBindings;
using System;

namespace Other.UI
{
  /// the inspector's own widgets: what a window that inspects an object is built from. the
  ///  engine draws each, so such a window looks like the editor's
  public static partial class Widgets
  {
    [NativeFunction("UIObjectHeader")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int, ulong, NativeBool32> NativeObjectHeader;
    [NativeFunction("UIBeginComponentSection")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, float, float, float, float, NativeBool32, NativeBool32*, NativeBool32> NativeBeginComponentSection;
    [NativeFunction("UIEndComponentSection")]
    internal static unsafe delegate* unmanaged[Cdecl]<void> NativeEndComponentSection;
    [NativeFunction("UIAddComponentButton")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32> NativeAddComponentButton;
    [NativeFunction("UIPropertyBool")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, NativeBool32*, NativeBool32> NativePropertyBool;
    [NativeFunction("UIPropertyLabelColor")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32, float, float, float, float, void> NativePropertyLabelColor;
    [NativeFunction("UIPropertyFloat")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, float*, float, NativeBool32> NativePropertyFloat;
    [NativeFunction("UIPropertyInt32")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int*, NativeBool32> NativePropertyInt32;
    [NativeFunction("UIPropertyUInt32")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, uint*, NativeBool32> NativePropertyUInt32;
    [NativeFunction("UIPropertyInt64")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, long*, NativeBool32> NativePropertyInt64;
    [NativeFunction("UIPropertyUInt64")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, ulong*, NativeBool32> NativePropertyUInt64;
    [NativeFunction("UIPropertyVec2")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, float*, float, NativeBool32> NativePropertyVec2;
    [NativeFunction("UIPropertyVec3")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, float*, float, NativeBool32> NativePropertyVec3;
    [NativeFunction("UIPropertyVec4")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, float*, float, NativeBool32> NativePropertyVec4;
    [NativeFunction("UIPropertyText")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, byte*, int, NativeBool32> NativePropertyText;
    [NativeFunction("UIPropertyAsset")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int, byte*, byte*, int, NativeBool32> NativePropertyAsset;
    [NativeFunction("UIAssetDropTarget")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int, NativeBool32> NativeAssetDropTarget;
    [NativeFunction("UIAssetDropTargetOf")]
    internal static unsafe delegate* unmanaged[Cdecl]<uint, byte*, int, int*, NativeBool32> NativeAssetDropTargetOf;
    [NativeFunction("UIAssetDragSource")]
    internal static unsafe delegate* unmanaged[Cdecl]<byte*, int, NativeBool32> NativeAssetDragSource;

    /// the longest text a row edits, in bytes of UTF-8 with its terminator
    public const int kTextSize = 256;
    private const int kPathSize = 512;

    /// text the engine edits in place. one is enough: a row is drawn and read at once
    private static readonly byte[] text_buffer = new byte[kPathSize];
    /// the path an asset's row is given, with its terminator
    private static readonly byte[] path_buffer = new byte[kPathSize];

    /// the header of the object being inspected, with its name to edit. true when another
    ///  name was entered, which name then is. the name is given and not asked for, since
    ///  asking the engine for it makes a string each time
    public static bool ObjectHeader(ref string name, ulong object_id)
    {
      Utf8Arg.Fill(name, text_buffer.AsSpan(0, kTextSize));
      unsafe
      {
        fixed (byte* buffer = text_buffer)
        {
          if (!NativeObjectHeader(buffer, kTextSize, object_id))
          {
            return false;
          }
        }
      }
      name = Utf8Arg.Read(text_buffer.AsSpan(0, kTextSize));
      return true;
    }

    /// a component's section: its header, which opens and shuts it. true while it is open.
    ///  EndComponentSection is called either way. remove is true when its remove button
    ///  was clicked, which a section that is not removable does not have
    public static bool BeginComponentSection(string name, Vec4 color, bool removable, out bool remove)
    {
      unsafe
      {
        using var name_utf8 = new Utf8Arg(name, stackalloc byte[Utf8Arg.StackSize]);
        NativeBool32 asked = false;
        bool open = NativeBeginComponentSection(name_utf8.Pointer, color.X, color.Y, color.Z, color.W, removable, &asked);
        remove = asked;
        return open;
      }
    }

    public static bool BeginComponentSection(ComponentType type, out bool remove)
    {
      return BeginComponentSection(type.Name, type.Color, type.Removable, out remove);
    }

    public static void EndComponentSection() { unsafe { NativeEndComponentSection(); } }

    [NativeFunction("UISetNextComponentSectionOpen")]
    internal static unsafe delegate* unmanaged[Cdecl]<NativeBool32, void> NativeSetNextComponentSectionOpen;

    /// the next component section is drawn open, or shut, whatever it was
    public static void SetNextComponentSectionOpen(bool open) { unsafe { NativeSetNextComponentSectionOpen(open); } }

    public static bool AddComponentButton(string label)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        return NativeAddComponentButton(label_utf8.Pointer);
      }
    }

    /// the rows drawn next write their labels in a colour of the caller's, until it is
    ///  taken off again with null: how a row is marked
    public static void PropertyLabelColor(Vec4? color)
    {
      unsafe
      {
        Vec4 c = color ?? default;
        NativePropertyLabelColor(color.HasValue, c.X, c.Y, c.Z, c.W);
      }
    }

    /// a row for a value: its label, and the field that edits it. true when it was changed
    public static bool PropertyBool(string label, ref bool value)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        NativeBool32 on = value;
        bool changed = NativePropertyBool(label_utf8.Pointer, &on);
        value = on;
        return changed;
      }
    }

    public static bool PropertyFloat(string label, ref float value, float speed = 0.1f)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        fixed (float* at = &value)
        {
          return NativePropertyFloat(label_utf8.Pointer, at, speed);
        }
      }
    }

    public static bool PropertyInt(string label, ref int value)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        fixed (int* at = &value)
        {
          return NativePropertyInt32(label_utf8.Pointer, at);
        }
      }
    }

    public static bool PropertyUInt(string label, ref uint value)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        fixed (uint* at = &value)
        {
          return NativePropertyUInt32(label_utf8.Pointer, at);
        }
      }
    }

    public static bool PropertyLong(string label, ref long value)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        fixed (long* at = &value)
        {
          return NativePropertyInt64(label_utf8.Pointer, at);
        }
      }
    }

    public static bool PropertyULong(string label, ref ulong value)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        fixed (ulong* at = &value)
        {
          return NativePropertyUInt64(label_utf8.Pointer, at);
        }
      }
    }

    public static bool PropertyVec2(string label, ref Vec2 value, float speed = 0.1f)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        float* xy = stackalloc float[2] { value.X, value.Y };
        bool changed = NativePropertyVec2(label_utf8.Pointer, xy, speed);
        value = new Vec2(xy[0], xy[1]);
        return changed;
      }
    }

    public static bool PropertyVec3(string label, ref Vec3 value, float speed = 0.1f)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        float* xyz = stackalloc float[3] { value.X, value.Y, value.Z };
        bool changed = NativePropertyVec3(label_utf8.Pointer, xyz, speed);
        value = new Vec3(xyz[0], xyz[1], xyz[2]);
        return changed;
      }
    }

    public static bool PropertyVec4(string label, ref Vec4 value, float speed = 0.1f)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        float* xyzw = stackalloc float[4] { value.X, value.Y, value.Z, value.W };
        bool changed = NativePropertyVec4(label_utf8.Pointer, xyzw, speed);
        value = new Vec4(xyzw[0], xyzw[1], xyzw[2], xyzw[3]);
        return changed;
      }
    }

    /// text of up to kTextSize bytes. a string is made only when it was changed
    public static bool PropertyText(string label, ref string text)
    {
      Utf8Arg.Fill(text, text_buffer.AsSpan(0, kTextSize));
      if (!PropertyTextBytes(label, text_buffer.AsSpan(0, kTextSize)))
      {
        return false;
      }
      text = Utf8Arg.Read(text_buffer.AsSpan(0, kTextSize));
      return true;
    }

    /// the same on text that is already UTF-8 with its terminator, edited in place
    internal static bool PropertyTextBytes(string label, Span<byte> text)
    {
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        fixed (byte* buffer = text)
        {
          return NativePropertyText(label_utf8.Pointer, buffer, text.Length);
        }
      }
    }

    /// a row for an asset held as the path a scene saves it by: the slot that names it,
    ///  which takes one dropped on it from the asset browser and opens the list of those
    ///  there are when it is clicked. only an asset of that kind is taken; of any, for
    ///  Other. true when another, or none, was chosen: path is then its path, or empty
    public static bool PropertyAsset(string label, ref string path, AssetKind kind = AssetKind.Other)
    {
      Span<byte> held = stackalloc byte[kPathSize];
      int length = System.Text.Encoding.UTF8.GetByteCount(path);
      if (length >= kPathSize)
      {
        PropertyDisplay(label, path);
        return false;
      }
      System.Text.Encoding.UTF8.GetBytes(path, held);
      if (!PropertyAssetBytes(label, held.Slice(0, length), (int)kind, out ReadOnlySpan<byte> chosen))
      {
        return false;
      }
      path = System.Text.Encoding.UTF8.GetString(chosen);
      return true;
    }

    /// the same on a path that is already UTF-8, of fewer than kPathSize bytes. kind is the
    ///  engine's own number for a kind of asset, or less than 0 for any. chosen is good
    ///  until the next row is drawn
    internal static bool PropertyAssetBytes(string label, ReadOnlySpan<byte> path, int kind, out ReadOnlySpan<byte> chosen)
    {
      chosen = default;
      path.CopyTo(path_buffer);
      path_buffer[path.Length] = 0;
      unsafe
      {
        using var label_utf8 = new Utf8Arg(label, stackalloc byte[Utf8Arg.StackSize]);
        fixed (byte* held = path_buffer)
        {
          fixed (byte* buffer = text_buffer)
          {
            if (!NativePropertyAsset(label_utf8.Pointer, kind < 0 ? (int)AssetKind.Other : kind, held, buffer, kPathSize))
            {
              return false;
            }
          }
        }
      }
      int end = text_buffer.AsSpan().IndexOf((byte)0);
      chosen = text_buffer.AsSpan(0, end < 0 ? 0 : end);
      return true;
    }

    /// what a dragged asset is carried as, for a drop target that asks ImGui itself
    public const string kAssetPayload = "OTHER_ASSET_DRAG";

    /// after an item: a file is dragged from it, as an asset of that kind, onto anything
    ///  that takes one: an asset field, the Scene View, a window's own drop target. true
    ///  while it is being dragged
    public static bool AssetDragSource(string file, AssetKind kind)
    {
      if (kind == AssetKind.Other)
      {
        return false;
      }
      unsafe
      {
        using var file_utf8 = new Utf8Arg(file, stackalloc byte[Utf8Arg.StackSize]);
        return NativeAssetDragSource(file_utf8.Pointer, (int)kind);
      }
    }

    public static bool AssetDragSource(Asset asset)
    {
      return !asset.IsFolder && AssetDragSource(asset.File, asset.Kind);
    }

    /// after an item: the file of the asset dropped on it this frame, when its kind is one
    ///  of those given; of any kind for none. an asset of another kind is not taken, and
    ///  the item is not lit while it is held over it. null when none was dropped
    public static string? AssetDropTarget(out AssetKind kind, params AssetKind[] kinds)
    {
      uint mask = 0;
      foreach (AssetKind wanted in kinds)
      {
        mask |= 1u << (int)wanted;
      }
      kind = AssetKind.Other;
      unsafe
      {
        fixed (byte* buffer = text_buffer)
        {
          int dropped_kind = 0;
          if (!NativeAssetDropTargetOf(mask, buffer, kPathSize, &dropped_kind))
          {
            return null;
          }
          kind = dropped_kind >= 0 && dropped_kind <= (int)AssetKind.Other ? (AssetKind)dropped_kind : AssetKind.Other;
          return Utf8Arg.Read(buffer);
        }
      }
    }

    /// after an item: the path of the asset that a drag dropped on it this frame, whatever
    ///  its kind. null when none was
    public static string? AssetDropTarget()
    {
      unsafe
      {
        fixed (byte* buffer = text_buffer)
        {
          return NativeAssetDropTarget(buffer, kPathSize) ? Utf8Arg.Read(buffer) : null;
        }
      }
    }
  }
}
