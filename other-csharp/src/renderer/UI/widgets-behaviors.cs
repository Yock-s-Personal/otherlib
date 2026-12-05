using Other.Core;
using OtherCsBindings;
using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.Reflection;
using System.Text;

namespace Other.UI
{
  /// the rows of an object's scripts: each behaviour's switch, then its saved fields. what
  ///  a behaviour's fields are and what they hold is asked of the engine, which asks the
  ///  behaviour's runtime; nothing here asks .NET, so a behaviour that is not .NET would be
  ///  drawn the same way. the rows themselves (DrawFields) are the ones a component of the
  ///  engine's own is drawn by: both say what their fields are in the one form
  public static partial class Widgets
  {
    [NativeFunction("BehaviorCount")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int> NativeBehaviorCount;
    [NativeFunction("BehaviorAt")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, int, NativeBool32*, NativeBool32*, byte*> NativeBehaviorAt;
    [NativeFunction("BehaviorSetEnabledOn")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, byte*, NativeBool32, NativeBool32> NativeBehaviorSetEnabledOn;
    [NativeFunction("BehaviorDescribe")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, byte*, byte*, int, int> NativeBehaviorDescribe;
    [NativeFunction("BehaviorCapture")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, byte*, byte*, int, int> NativeBehaviorCapture;
    [NativeFunction("BehaviorApply")]
    internal static unsafe delegate* unmanaged[Cdecl]<ulong, byte*, byte*, int, void> NativeBehaviorApply;

    /// one behaviour of the object being drawn, kept so that its name is not made into a
    ///  string every frame
    private sealed class BehaviorRow
    {
      public string type_name = "";
      /// what a field of it is named with before it, where rows are marked: made once
      public string? marked_inside;
      /// with its terminator, as the engine is given it
      public byte[] type_utf8 = Array.Empty<byte>();
      public string class_name = "";
      public string name_space = "";
      /// what was said of a Lua behaviour's fields as its file was read
      public string[] notes = Array.Empty<string>();
    }

    private static readonly List<BehaviorRow> behavior_rows = new();
    private static ulong behavior_rows_of;
    /// the project's Lua as of the rows: run again, its behaviours may have other fields
    private static ulong behavior_rows_stamp;
    /// what a type's fields are, by its name. forgotten when a script assembly is unloaded:
    ///  the next build's type may have other fields
    private static readonly Dictionary<string, FieldDescription[]> field_descriptions = new();
    /// what is said under a type's rows of the fields it has that are not saved. empty for none
    private static readonly Dictionary<string, string> skipped_notes = new();
    /// a text longer than a row's own room is edited here
    private static byte[] long_text = Array.Empty<byte>();
    private static bool watching_script_unloads;
    private static byte[] field_values = new byte[1024];
    private static readonly FieldWriter field_edit = new();
    /// where a row that was changed writes its field: the edit, or while one of a list is
    ///  drawn, a place of that list's own
    private static FieldWriter edit = field_edit;
    private static readonly List<FieldWriter> list_edits = new();
    private static int list_depth;
    private static readonly List<string> index_labels = new();
    /// how far a number goes for each pixel it is dragged
    private static float field_speed = 0.1f;
    private static Vec4 text_muted;
    private static Vec4 text_disabled;

    /// the rows of the object's behaviours. true when the user changed something: a switch,
    ///  or a field, which the behaviour has by the time this returns
    public static bool Behaviors(SceneObject item)
    {
      if (item == null || !item.IsAlive)
      {
        return false;
      }
      if (!watching_script_unloads)
      {
        watching_script_unloads = true;
        ScriptAssemblies.Unloading += ForgetDescriptions;
      }

      text_muted = Theme.Color("core.text_muted");
      text_disabled = Theme.Color("core.text_disabled");

      ulong id = item.ObjectID;
      RefreshBehaviorRows(id);
      if (behavior_rows.Count == 0)
      {
        UIWidgets.TextDisabled("No behaviors attached.");
        return false;
      }

      bool changed = false;
      for (int i = 0; i < behavior_rows.Count; i++)
      {
        changed |= DrawBehavior(id, i, behavior_rows[i]);
      }
      return changed;
    }

    private static void ForgetDescriptions(Assembly assembly)
    {
      field_descriptions.Clear();
      skipped_notes.Clear();
      behavior_rows.Clear();
      behavior_rows_of = 0;
      if (assembly == typeof(Widgets).Assembly)
      {
        ScriptAssemblies.Unloading -= ForgetDescriptions;
        watching_script_unloads = false;
      }
    }

    /// the rows are made again only when the object, or what it has, is not what they say
    private static void RefreshBehaviorRows(ulong id)
    {
      unsafe
      {
        int count = NativeBehaviorCount(id);
        /// a name two assemblies have may mean the other's type from one frame to the next,
        ///  with no assembly unloaded: its fields are then another type's
        ulong stamp = BehaviorNames.NativeStamp() + ScriptTypes.Stamp;
        if (stamp != behavior_rows_stamp)
        {
          behavior_rows_stamp = stamp;
          field_descriptions.Clear();
          skipped_notes.Clear();
          behavior_rows.Clear();
        }
        bool same = id == behavior_rows_of && count == behavior_rows.Count;
        NativeBool32 enabled = false;
        NativeBool32 built = false;
        for (int i = 0; same && i < count; i++)
        {
          same = SameText(NativeBehaviorAt(id, i, &enabled, &built), behavior_rows[i].type_utf8);
        }
        if (same)
        {
          return;
        }

        behavior_rows_of = id;
        behavior_rows.Clear();
        for (int i = 0; i < count; i++)
        {
          string type_name = Utf8Arg.Read(NativeBehaviorAt(id, i, &enabled, &built));
          byte[] utf8 = new byte[Encoding.UTF8.GetByteCount(type_name) + 1];
          Encoding.UTF8.GetBytes(type_name, utf8);
          /// a name may say its language, and one that is not built is its name's
          bool lua = type_name.StartsWith(BehaviorNames.kLuaPrefix, StringComparison.Ordinal) || BehaviorNames.NativeLanguageAt(id, i) == 1;
          string name = type_name;
          if (name.StartsWith(BehaviorNames.kLuaPrefix, StringComparison.Ordinal))
          {
            name = name.Substring(BehaviorNames.kLuaPrefix.Length);
          }
          else if (name.StartsWith(BehaviorNames.kCsPrefix, StringComparison.Ordinal))
          {
            name = name.Substring(BehaviorNames.kCsPrefix.Length);
          }
          int dot = lua ? -1 : name.LastIndexOf('.');
          behavior_rows.Add(new BehaviorRow
          {
            type_name = type_name,
            type_utf8 = utf8,
            class_name = dot < 0 ? name : name.Substring(dot + 1),
            name_space = lua ? "Lua" : dot < 0 ? "" : name.Substring(0, dot),
            notes = lua ? BehaviorNames.Notes(name) : Array.Empty<string>(),
          });
        }
      }
    }

    /// whether text the engine handed back is the text kept, which has its terminator
    private static unsafe bool SameText(byte* text, byte[] kept)
    {
      if (text == null)
      {
        return kept.Length <= 1;
      }
      for (int i = 0; i < kept.Length; i++)
      {
        if (text[i] != kept[i])
        {
          return false;
        }
      }
      return true;
    }

    private static bool DrawBehavior(ulong id, int index, BehaviorRow row)
    {
      bool changed = false;
      UIWidgets.PushID(index);
      bool open = UIWidgets.TreeNodeEx(row.class_name, TreeNodeFlags.DefaultOpen | TreeNodeFlags.Framed | TreeNodeFlags.SpanAvailWidth);
      if (row.name_space.Length > 0)
      {
        UIWidgets.SameLine();
        UIWidgets.TextDisabled(row.name_space);
      }

      if (open)
      {
        unsafe
        {
          NativeBool32 was_enabled = false;
          NativeBool32 built = false;
          NativeBehaviorAt(id, index, &was_enabled, &built);

          bool enabled = was_enabled;
          if (PropertyBool("Enabled", ref enabled))
          {
            fixed (byte* type = row.type_utf8)
            {
              NativeBehaviorSetEnabledOn(id, type, enabled);
            }
            changed = true;
          }

          /// what its file's `fields` left unsaid, with the line to write
          foreach (string note in row.notes)
          {
            UIWidgets.PushStyleColor(StyleColor.Text, Theme.Color("core.text_friendly_alert"));
            UIWidgets.TextWrapped(note);
            UIWidgets.PopStyleColor();
          }

          bool removed = false;
          if (UIWidgets.SmallButton("Remove"))
          {
            fixed (byte* type = row.type_utf8)
            {
              removed = BehaviorNames.NativeRemoveNamed(id, type);
            }
          }
          if (removed)
          {
            /// the rows are of what the object had: read again at the next frame
            behavior_rows_of = 0;
            changed = true;
          }
          else if (!built)
          {
            PropertyDisplay("Status", "not built; its saved values are kept", text_disabled);
          }
          else
          {
            changed |= DrawBehaviorFields(id, row);
          }
        }
        UIWidgets.TreePop();
      }
      UIWidgets.PopID();
      return changed;
    }

    private static unsafe bool DrawBehaviorFields(ulong id, BehaviorRow row)
    {
      FieldDescription[]? described = Described(id, row);
      if (described == null)
      {
        PropertyDisplay("Status", "what its fields are could not be read", text_disabled);
        return false;
      }

      int size;
      fixed (byte* type = row.type_utf8)
      {
        fixed (byte* values = field_values)
        {
          size = NativeBehaviorCapture(id, type, values, field_values.Length);
        }
        if (size > field_values.Length)
        {
          field_values = new byte[size * 2];
          fixed (byte* values = field_values)
          {
            size = NativeBehaviorCapture(id, type, values, field_values.Length);
          }
        }
      }
      if (size <= 0 || size > field_values.Length)
      {
        return false;
      }

      /// what is changed is written as a stream of its own, of only the fields that changed
      field_edit.Clear();
      int count_at = field_edit.Reserve32();
      uint count = 0;
      /// a behavior's field is named with the behavior before it
      if (MarkedFields != null)
      {
        marked_inside = row.marked_inside ??= row.type_name + ".";
      }
      DrawFields(described, field_values.AsSpan(0, size), null, ref count);
      marked_inside = "";
      if (skipped_notes.TryGetValue(row.type_name, out string? note) && note.Length > 0)
      {
        UIWidgets.TextDisabled(note);
      }
      if (count == 0)
      {
        return false;
      }

      field_edit.Patch32(count_at, count);
      fixed (byte* type = row.type_utf8)
      {
        fixed (byte* given = field_edit.Written)
        {
          NativeBehaviorApply(id, type, given, field_edit.Length);
        }
      }
      return true;
    }

    private static unsafe FieldDescription[]? Described(ulong id, BehaviorRow row)
    {
      if (field_descriptions.TryGetValue(row.type_name, out FieldDescription[]? known))
      {
        return known;
      }

      byte[] stream = new byte[1024];
      int size;
      fixed (byte* type = row.type_utf8)
      {
        fixed (byte* bytes = stream)
        {
          size = NativeBehaviorDescribe(id, type, bytes, stream.Length);
        }
        if (size > stream.Length)
        {
          stream = new byte[size];
          fixed (byte* bytes = stream)
          {
            size = NativeBehaviorDescribe(id, type, bytes, stream.Length);
          }
        }
      }

      FieldDescription[]? described = size >= 0 && size <= stream.Length ? FieldDescription.Read(stream.AsSpan(0, size)) : null;
      if (described == null)
      {
        Core.Logger.LogError($"What the fields of the behavior '{row.type_name}' are could not be read: its rows are not drawn.");
        return null;
      }
      field_descriptions[row.type_name] = described;

      /// said once, under the rows: a field that is not there is not one that was forgotten
      var names = new StringBuilder();
      SkippedIn(described, "", names);
      skipped_notes[row.type_name] = names.Length > 0 ? $"Not saved, and not shown: {names}. A field of that kind cannot be." : "";
      return described;
    }

    private static void SkippedIn(FieldDescription[] described, string inside, StringBuilder names)
    {
      foreach (FieldDescription d in described)
      {
        if (d.Kind == FieldKind.None)
        {
          names.Append(names.Length > 0 ? ", " : "").Append(inside).Append(d.Name);
        }
        SkippedIn(d.Fields, inside + d.Name + ".", names);
      }
    }

    /// the fields that are drawn marked by the rows drawn next, each by its name: one of
    ///  a struct inside as "settings.mass", a behavior's as "Mover.speed". null for none.
    ///  whoever sets it takes it off again when its rows are drawn
    public static IReadOnlyList<string>? MarkedFields;
    /// the colour a marked row's text is in
    public static Vec4 MarkedColor = new(0.45f, 0.75f, 1f, 1f);
    /// the marked field whose row was right-clicked while its rows were drawn, and what
    ///  its row is called; null when none was. whoever reads it sets it to null
    public static string? MarkedFieldClicked;
    public static string MarkedFieldLabel = "";
    /// what the names of the rows being drawn begin with: the structs they are inside
    private static string marked_inside = "";

    private static bool IsMarked(string name)
    {
      IReadOnlyList<string> marked = MarkedFields!;
      for (int i = 0; i < marked.Count; i++)
      {
        string one = marked[i];
        if (one.Length == marked_inside.Length + name.Length && one.StartsWith(marked_inside, StringComparison.Ordinal) && one.EndsWith(name, StringComparison.Ordinal))
        {
          return true;
        }
      }
      return false;
    }

    /// a row for each field. mixed, where there is one, says which of them do not hold
    ///  the same in every object the rows are drawn for: those are marked
    private static void DrawFields(FieldDescription[] described, ReadOnlySpan<byte> values, bool[]? mixed, ref uint count)
    {
      string? group = null;
      bool group_open = true;
      for (int i = 0; i < described.Length; i++)
      {
        FieldDescription d = described[i];
        /// one that is told and cannot be saved has no row
        if (d.Kind == FieldKind.None)
        {
          continue;
        }
        /// the fields that share a group are under one node, which can be folded away
        if (group == null || group != d.Group)
        {
          if (group != null && group.Length > 0 && group_open)
          {
            UIWidgets.TreePop();
          }
          group = d.Group;
          group_open = d.Group.Length == 0 || UIWidgets.TreeNodeEx(d.Group, TreeNodeFlags.DefaultOpen);
        }
        if (!group_open)
        {
          continue;
        }

        if (d.Separator)
        {
          UIWidgets.Separator();
        }
        UIWidgets.PushID(d.Name);
        if (!FieldReader.Find(values, d.NameUtf8, out FieldEntry field) || field.Kind != d.Kind)
        {
          PropertyDisplay(d.Label, "<unreadable>", text_disabled);
        }
        else if (MarkedFields == null)
        {
          DrawField(d, field, mixed != null && mixed[i] ? d.MixedLabel : d.Label, ref count);
        }
        else if (d.Kind == FieldKind.Struct)
        {
          /// a struct is not marked itself: the fields inside it are, by its name and theirs
          string outside = marked_inside;
          marked_inside = outside + d.Name + ".";
          DrawField(d, field, d.Label, ref count);
          marked_inside = outside;
        }
        else
        {
          bool marked = IsMarked(d.Name);
          float top = UIWidgets.CursorScreenPos.Y;
          if (marked)
          {
            PropertyLabelColor(MarkedColor);
          }
          DrawField(d, field, mixed != null && mixed[i] ? d.MixedLabel : d.Label, ref count);
          if (marked)
          {
            PropertyLabelColor(null);
            /// anywhere on its row, the label as well as the value
            Vec2 window = UIWidgets.GetWindowPos();
            if (UIWidgets.IsMouseClicked(MouseButton.Right) && UIWidgets.IsMouseHoveringRect(new Vec2(window.X, top), new Vec2(window.X + UIWidgets.GetWindowSize().X, UIWidgets.CursorScreenPos.Y)))
            {
              MarkedFieldClicked = marked_inside + d.Name;
              MarkedFieldLabel = d.Label;
            }
          }
        }
        UIWidgets.PopID();
      }
      if (group != null && group.Length > 0 && group_open)
      {
        UIWidgets.TreePop();
      }
    }

    /// starts a field of the edit, and ends it: what is written between is its body
    private static int BeginEdit(FieldDescription d)
    {
      edit.U16((ushort)d.NameUtf8.Length);
      edit.Bytes(d.NameUtf8);
      edit.U8((byte)d.Kind);
      return edit.Reserve32();
    }

    private static void EndEdit(int size_at, ref uint count)
    {
      edit.Patch32(size_at, (uint)(edit.Length - size_at - 4));
      count++;
    }

    /// what a mask of layers is shown as: the names of those it has
    private static string LayersText(string[] layers, uint mask)
    {
      uint named = layers.Length >= 32 ? 0xFFFFFFFF : (1u << layers.Length) - 1;
      if ((mask & named) == 0)
      {
        return "None";
      }
      if ((mask & named) == named && layers.Length > 1)
      {
        return "All";
      }
      string text = "";
      for (int n = 0; n < layers.Length; n++)
      {
        if ((mask & (1u << n)) != 0)
        {
          text = text.Length == 0 ? layers[n] : text + ", " + layers[n];
        }
      }
      return text;
    }

    /// one field. when it is changed, the field with its new value goes into the edit
    private static void DrawField(FieldDescription d, FieldEntry f, string label, ref uint count)
    {
      ReadOnlySpan<byte> body = f.Body;
      if (d.ReadOnly && d.Kind != FieldKind.Struct && d.Kind != FieldKind.List)
      {
        PropertyDisplay(label, ShownText(d, body), text_muted);
        FieldTooltip(d);
        return;
      }

      switch (d.Kind)
      {
        case FieldKind.Bool:
        {
          bool on = body.Length == 1 && body[0] != 0;
          if (PropertyBool(label, ref on))
          {
            int at = BeginEdit(d);
            edit.U8(on ? (byte)1 : (byte)0);
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.Int32:
        {
          int v = body.Length == 4 ? BinaryPrimitives.ReadInt32LittleEndian(body) : 0;
          if (PropertyInt(label, ref v))
          {
            int at = BeginEdit(d);
            edit.I32(v);
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.UInt32:
        {
          uint v = body.Length == 4 ? BinaryPrimitives.ReadUInt32LittleEndian(body) : 0;
          if (d.LayerMask)
          {
            /// a tick for each layer the project names: the value is their bits
            string[] layers = Physics.LayerNames;
            BeginPropertyRow(label);
            if (UIWidgets.BeginCombo("##value", LayersText(layers, v)))
            {
              for (int n = 0; n < layers.Length; n++)
              {
                uint layer = 1u << n;
                if (UIWidgets.Selectable(layers[n], (v & layer) != 0, SelectableFlags.NoAutoClosePopups))
                {
                  int at = BeginEdit(d);
                  edit.U32(v ^ layer);
                  EndEdit(at, ref count);
                }
              }
              UIWidgets.EndCombo();
            }
            EndPropertyRow();
            break;
          }
          if (PropertyUInt(label, ref v))
          {
            int at = BeginEdit(d);
            edit.U32(v);
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.Int64:
        {
          long v = body.Length == 8 ? BinaryPrimitives.ReadInt64LittleEndian(body) : 0;
          if (PropertyLong(label, ref v))
          {
            int at = BeginEdit(d);
            edit.I64(v);
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.UInt64:
        {
          ulong v = body.Length == 8 ? BinaryPrimitives.ReadUInt64LittleEndian(body) : 0;
          if (PropertyULong(label, ref v))
          {
            int at = BeginEdit(d);
            edit.U64(v);
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.Float:
        case FieldKind.Double:
        {
          /// a double is edited as a float: the widgets are floats
          float v = 0f;
          if (d.Kind == FieldKind.Double && body.Length == 8)
          {
            v = (float)BinaryPrimitives.ReadDoubleLittleEndian(body);
          }
          else if (body.Length == 4)
          {
            v = BinaryPrimitives.ReadSingleLittleEndian(body);
          }

          bool changed;
          if (d.HasRange)
          {
            BeginPropertyRow(label);
            changed = UIWidgets.SliderFloat("##value", ref v, d.Min, d.Max);
            EndPropertyRow();
          }
          else
          {
            changed = PropertyFloat(label, ref v, field_speed);
          }
          if (changed)
          {
            int at = BeginEdit(d);
            if (d.Kind == FieldKind.Double)
            {
              edit.F64(v);
            }
            else
            {
              edit.F32(v);
            }
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.Text:
        {
          /// a text is as long as it is: one too long for the row's own room is edited in
          ///  room made for it, with as much again to grow into
          Span<byte> text = text_buffer.AsSpan(0, kTextSize);
          if (body.Length >= kTextSize)
          {
            if (long_text.Length < body.Length * 2 + kTextSize)
            {
              long_text = new byte[body.Length * 2 + kTextSize];
            }
            text = long_text;
          }
          body.CopyTo(text);
          text[body.Length] = 0;
          if (PropertyTextBytes(label, text))
          {
            int end = text.IndexOf((byte)0);
            int at = BeginEdit(d);
            edit.Bytes(text.Slice(0, end < 0 ? text.Length : end));
            EndEdit(at, ref count);
          }
          else if (d.NamesObject)
          {
            /// the name of an object is typed, or the object is dropped on the row
            SceneObject? dropped = ObjectDropTarget();
            if (dropped != null)
            {
              int at = BeginEdit(d);
              edit.Utf8(dropped.Name);
              EndEdit(at, ref count);
            }
          }
          break;
        }

        case FieldKind.Enum:
        {
          BeginPropertyRow(label);
          if (d.Flags)
          {
            /// a tick for each member: the value is the names of those that are ticked
            bool none = body.Length == 0 || (body.Length == 1 && body[0] == (byte)'0');
            if (UIWidgets.BeginCombo("##value", none ? "None" : ShownText(d, body)))
            {
              for (int m = 0; m < d.Members.Length; m++)
              {
                bool has = HasMember(body, d.MembersUtf8[m]);
                if (!UIWidgets.Selectable(d.Shown[m], has, SelectableFlags.NoAutoClosePopups))
                {
                  continue;
                }
                int at = BeginEdit(d);
                int start = edit.Length;
                for (int n = 0; n < d.Members.Length; n++)
                {
                  if (n == m ? has : !HasMember(body, d.MembersUtf8[n]))
                  {
                    continue;
                  }
                  if (edit.Length > start)
                  {
                    edit.U8((byte)',');
                    edit.U8((byte)' ');
                  }
                  edit.Bytes(d.MembersUtf8[n]);
                }
                /// none of them is the number, which every runtime reads
                if (edit.Length == start)
                {
                  edit.U8((byte)'0');
                }
                EndEdit(at, ref count);
              }
              UIWidgets.EndCombo();
            }
            EndPropertyRow();
            break;
          }

          int current = -1;
          for (int m = 0; m < d.MembersUtf8.Length && current < 0; m++)
          {
            current = body.SequenceEqual(d.MembersUtf8[m]) ? m : -1;
          }
          if (UIWidgets.BeginCombo("##value", current >= 0 ? d.Shown[current] : ShownText(d, body)))
          {
            for (int m = 0; m < d.Members.Length; m++)
            {
              if (UIWidgets.Selectable(d.Shown[m], m == current) && m != current)
              {
                int at = BeginEdit(d);
                edit.Bytes(d.MembersUtf8[m]);
                EndEdit(at, ref count);
              }
            }
            UIWidgets.EndCombo();
          }
          EndPropertyRow();
          break;
        }

        case FieldKind.Vec2:
        {
          if (body.Length != 8)
          {
            break;
          }
          var v = new Vec2(Float(body, 0), Float(body, 1));
          if (PropertyVec2(label, ref v, field_speed))
          {
            int at = BeginEdit(d);
            edit.F32(v.X);
            edit.F32(v.Y);
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.Vec3:
        {
          if (body.Length != 12)
          {
            break;
          }
          var v = new Vec3(Float(body, 0), Float(body, 1), Float(body, 2));
          bool changed;
          if (d.Color)
          {
            BeginPropertyRow(label);
            changed = UIWidgets.ColorEdit3("##value", ref v);
            EndPropertyRow();
          }
          else
          {
            changed = PropertyVec3(label, ref v, field_speed);
          }
          if (changed)
          {
            int at = BeginEdit(d);
            edit.F32(v.X);
            edit.F32(v.Y);
            edit.F32(v.Z);
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.Quat when !d.Color:
        {
          /// a rotation is edited as the degrees round each axis that make it
          if (body.Length != 16)
          {
            break;
          }
          /// one that was never set is no rotation, and is shown as none
          var turn = new Quaternion(Float(body, 0), Float(body, 1), Float(body, 2), Float(body, 3));
          if (turn.X * turn.X + turn.Y * turn.Y + turn.Z * turn.Z + turn.W * turn.W < 1e-12f)
          {
            turn = new Quaternion(0f, 0f, 0f, 1f);
          }
          /// an angle of nothing is not shown with a sign
          Vec3 degrees = turn.ToEulerAngles();
          degrees = new Vec3(degrees.X + 0f, degrees.Y + 0f, degrees.Z + 0f);
          if (PropertyVec3(label, ref degrees, field_speed))
          {
            Quaternion made = Quaternion.FromEuler(degrees);
            int at = BeginEdit(d);
            edit.F32(made.X);
            edit.F32(made.Y);
            edit.F32(made.Z);
            edit.F32(made.W);
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.Vec4:
        case FieldKind.Quat:
        {
          if (body.Length != 16)
          {
            break;
          }
          var v = new Vec4(Float(body, 0), Float(body, 1), Float(body, 2), Float(body, 3));
          bool changed;
          if (d.Color)
          {
            BeginPropertyRow(label);
            changed = UIWidgets.ColorEdit4("##value", ref v);
            EndPropertyRow();
          }
          else
          {
            changed = PropertyVec4(label, ref v, field_speed);
          }
          if (changed)
          {
            int at = BeginEdit(d);
            edit.F32(v.X);
            edit.F32(v.Y);
            edit.F32(v.Z);
            edit.F32(v.W);
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.Asset:
        {
          /// the slot that names the asset: one is dropped on it from the asset browser,
          ///  or picked from the list a click on it opens
          if (body.Length >= kPathSize)
          {
            PropertyDisplay(label, ShownText(d, body), text_muted);
            break;
          }
          if (PropertyAssetBytes(label, body, d.AssetKind, out ReadOnlySpan<byte> chosen))
          {
            int at = BeginEdit(d);
            edit.Bytes(chosen);
            EndEdit(at, ref count);
          }
          break;
        }

        case FieldKind.Object:
        {
          /// an object is dragged onto the row from a list of them; where the field holds a
          ///  behaviour, only an object that has it is taken
          ulong held = body.Length == 8 ? BinaryPrimitives.ReadUInt64LittleEndian(body) : 0;
          bool cleared = ReferenceRow(label, held != 0 ? ObjectText(d, held) : "<none>", held != 0);
          SceneObject? dropped = ObjectDropTarget();
          if (dropped != null && d.Behavior.Length > 0 && !HasBehavior(dropped.ObjectID, d.Behavior))
          {
            Core.Logger.LogWarning($"'{dropped.Name}' was not put in '{label}': the field holds a {d.Behavior}, and that object has none.");
            dropped = null;
          }
          if (cleared || dropped != null)
          {
            int at = BeginEdit(d);
            edit.U64(dropped != null ? dropped.ObjectID : 0);
            EndEdit(at, ref count);
          }
          EndPropertyRow();
          break;
        }

        case FieldKind.Struct:
        {
          /// what nobody edits is shut until it is asked for
          if (!UIWidgets.TreeNodeEx(label, d.ReadOnly ? TreeNodeFlags.None : TreeNodeFlags.DefaultOpen))
          {
            break;
          }
          /// only what changed is given back: the struct's other fields are left as they are
          int rewind = edit.Length;
          int at = BeginEdit(d);
          int nested_at = edit.Reserve32();
          uint nested = 0;
          DrawFields(d.Fields, body, null, ref nested);
          if (nested > 0)
          {
            edit.Patch32(nested_at, nested);
            EndEdit(at, ref count);
          }
          else
          {
            edit.Truncate(rewind);
          }
          UIWidgets.TreePop();
          break;
        }

        case FieldKind.List:
          DrawList(d, body, label, ref count);
          break;

        default:
          PropertyDisplay(label, "<a kind this build cannot draw>", text_disabled);
          break;
      }

      FieldTooltip(d);
    }

    /// a list: a row for each one it holds with a way to take it out, and a way to add
    ///  one. a list that was changed goes into the edit whole
    private static void DrawList(FieldDescription d, ReadOnlySpan<byte> body, string label, ref uint count)
    {
      FieldDescription? one_is = d.Element;
      var counter = new ListReader(body);
      if (one_is == null || counter.Broken)
      {
        PropertyDisplay(label, "<unreadable>", text_disabled);
        return;
      }

      /// its heading says how many it holds, and stays the same node whatever that is
      ulong stamp = counter.Count | (ReferenceEquals(label, d.Label) ? 0UL : 1UL << 63);
      if (d.ShownLength != -3 || d.ShownStamp != stamp)
      {
        d.ShownLength = -3;
        d.ShownStamp = stamp;
        d.ShownText = $"{label} ({counter.Count})###list";
      }
      if (!UIWidgets.TreeNodeEx(d.ShownText, TreeNodeFlags.DefaultOpen))
      {
        return;
      }

      /// one of the list is drawn into a place of the list's own, as a stream of the one
      ///  field it is: the row that was changed leaves its field there
      while (list_edits.Count <= list_depth)
      {
        list_edits.Add(new FieldWriter());
      }
      FieldWriter outer = edit;
      FieldWriter mine = list_edits[list_depth];
      list_depth++;

      int changed = -1;
      int removed = -1;
      /// the one that changes places with the one after it
      int swapped = -1;
      int index = 0;
      var held = new ListReader(body);
      while (held.Next(out FieldEntry one))
      {
        UIWidgets.PushID(index);
        if (one.Kind != one_is.Kind)
        {
          PropertyDisplay(IndexLabel(index), "<unreadable>", text_disabled);
        }
        else
        {
          /// the first row changed in a frame is the one that is kept
          FieldWriter into = changed < 0 ? mine : Spare();
          into.Clear();
          into.U32(1);
          uint edits = 0;
          edit = into;
          DrawField(one_is, one, IndexLabel(index), ref edits);
          edit = outer;
          if (edits > 0 && changed < 0)
          {
            changed = index;
          }
        }
        if (!d.ReadOnly)
        {
          if (UIWidgets.SmallButton("Remove"))
          {
            removed = index;
          }
          if (index > 0)
          {
            UIWidgets.SameLine();
            if (UIWidgets.SmallButton("Up"))
            {
              swapped = index - 1;
            }
          }
          if (index + 1 < counter.Count)
          {
            UIWidgets.SameLine();
            if (UIWidgets.SmallButton("Down"))
            {
              swapped = index;
            }
          }
        }
        UIWidgets.PopID();
        index++;
      }
      bool add = !d.ReadOnly && UIWidgets.SmallButton("Add");
      list_depth--;
      UIWidgets.TreePop();

      if (changed < 0 && removed < 0 && swapped < 0 && !add)
      {
        return;
      }

      int at = BeginEdit(d);
      int count_at = edit.Reserve32();
      uint kept = 0;
      for (int place = 0; place < (int)counter.Count; place++)
      {
        /// what is written at a place is what was there, but for the two that change places
        index = place == swapped ? swapped + 1 : swapped >= 0 && place == swapped + 1 ? swapped : place;
        if (index != removed && OneAt(body, index, out FieldEntry one))
        {
          edit.U8((byte)one.Kind);
          int size_at = edit.Reserve32();
          if (index == changed && FieldReader.Find(mine.Written, one_is.NameUtf8, out FieldEntry given))
          {
            /// a struct's row gives back only what was changed in it: the rest is what it had
            if (one.Kind == FieldKind.Struct)
            {
              MergeFields(edit, one.Body, given.Body);
            }
            else
            {
              edit.Bytes(given.Body);
            }
          }
          else
          {
            edit.Bytes(one.Body);
          }
          edit.Patch32(size_at, (uint)(edit.Length - size_at - 4));
          kept++;
        }
      }
      if (add)
      {
        edit.U8((byte)one_is.Kind);
        int size_at = edit.Reserve32();
        WriteEmpty(edit, one_is);
        edit.Patch32(size_at, (uint)(edit.Length - size_at - 4));
        kept++;
      }
      edit.Patch32(count_at, kept);
      EndEdit(at, ref count);
    }

    /// the one of a list's body that is at that place. false past its end
    private static bool OneAt(ReadOnlySpan<byte> body, int place, out FieldEntry one)
    {
      var held = new ListReader(body);
      one = default;
      for (int i = 0; i <= place; i++)
      {
        if (!held.Next(out one))
        {
          return false;
        }
      }
      return true;
    }

    private static FieldWriter? spare_edit;

    /// where a row writes what is not kept
    private static FieldWriter Spare()
    {
      spare_edit ??= new FieldWriter();
      return spare_edit;
    }

    /// what one of a list is called: where it is in the list
    private static string IndexLabel(int index)
    {
      while (index_labels.Count <= index)
      {
        index_labels.Add($"[{index_labels.Count}]");
      }
      return index_labels[index];
    }

    /// a struct's fields as they were, with those the edit has as the edit has them
    private static void MergeFields(FieldWriter into, ReadOnlySpan<byte> was, ReadOnlySpan<byte> given)
    {
      int count_at = into.Reserve32();
      uint fields = 0;
      var reader = new FieldReader(was);
      while (reader.Next(out FieldEntry field))
      {
        into.U16((ushort)field.Name.Length);
        into.Bytes(field.Name);
        into.U8((byte)field.Kind);
        int size_at = into.Reserve32();
        if (!FieldReader.Find(given, field.Name, out FieldEntry changed) || changed.Kind != field.Kind)
        {
          into.Bytes(field.Body);
        }
        else if (field.Kind == FieldKind.Struct)
        {
          MergeFields(into, field.Body, changed.Body);
        }
        else
        {
          into.Bytes(changed.Body);
        }
        into.Patch32(size_at, (uint)(into.Length - size_at - 4));
        fields++;
      }
      into.Patch32(count_at, fields);
    }

    /// the body one of a list has when it is added: nothing, of its kind
    private static void WriteEmpty(FieldWriter into, FieldDescription d)
    {
      switch (d.Kind)
      {
        case FieldKind.Bool: into.U8(0); break;
        case FieldKind.Int32:
        case FieldKind.UInt32: into.U32(0); break;
        case FieldKind.Int64:
        case FieldKind.UInt64:
        case FieldKind.Object: into.U64(0); break;
        case FieldKind.Float: into.F32(0f); break;
        case FieldKind.Double: into.F64(0.0); break;
        case FieldKind.Enum:
          if (d.Flags || d.MembersUtf8.Length == 0)
          {
            into.U8((byte)'0');
          }
          else
          {
            into.Bytes(d.MembersUtf8[0]);
          }
          break;

        case FieldKind.Vec2:
        case FieldKind.Vec3:
        case FieldKind.Vec4:
        {
          /// a colour that is added can be seen
          int parts = d.Kind == FieldKind.Vec2 ? 2 : d.Kind == FieldKind.Vec3 ? 3 : 4;
          for (int i = 0; i < parts; i++)
          {
            into.F32(d.Color ? 1f : 0f);
          }
          break;
        }

        case FieldKind.Quat:
          into.F32(0f);
          into.F32(0f);
          into.F32(0f);
          into.F32(1f);
          break;

        /// no field of its own is said: each keeps what its type gives it
        case FieldKind.Struct:
        case FieldKind.List: into.U32(0); break;
        default: break;
      }
    }

    /// whether a value that is names with ", " between has that name
    private static bool HasMember(ReadOnlySpan<byte> names, ReadOnlySpan<byte> name)
    {
      while (names.Length > 0)
      {
        int comma = names.IndexOf((byte)',');
        if ((comma < 0 ? names : names.Slice(0, comma)).Trim((byte)' ').SequenceEqual(name))
        {
          return true;
        }
        names = comma < 0 ? default : names.Slice(comma + 1);
      }
      return false;
    }

    private static float Float(ReadOnlySpan<byte> body, int index)
    {
      return BinaryPrimitives.ReadSingleLittleEndian(body.Slice(index * 4));
    }

    private static void FieldTooltip(FieldDescription d)
    {
      if (d.Tooltip.Length > 0 && UIWidgets.IsItemHovered())
      {
        UIWidgets.SetTooltip(d.Tooltip);
      }
    }

    /// a row that names what a field holds, as wide as the row so that it is easy to drop
    ///  on, with a button before it that makes the field hold nothing. the row is left
    ///  open for its drop target: the caller ends it. true when the button was clicked
    private static bool ReferenceRow(string label, string text, bool holds)
    {
      BeginPropertyRow(label);
      bool cleared = false;
      if (holds)
      {
        cleared = UIWidgets.SmallButton("x");
        UIWidgets.SameLine();
      }
      UIWidgets.Selectable(text);
      return cleared;
    }

    /// a body as text, for a row that only shows it. the text is made again only when the
    ///  body is not the one it was made from
    private static string ShownText(FieldDescription d, ReadOnlySpan<byte> body)
    {
      if (d.ShownLength == body.Length && body.SequenceEqual(d.ShownBody.AsSpan(0, d.ShownLength)))
      {
        return d.ShownText;
      }
      if (d.ShownBody.Length < body.Length)
      {
        d.ShownBody = new byte[body.Length];
      }
      body.CopyTo(d.ShownBody);
      d.ShownLength = body.Length;
      d.ShownText = TextOf(d.Kind, body);
      return d.ShownText;
    }

    private static string TextOf(FieldKind kind, ReadOnlySpan<byte> body)
    {
      switch (kind)
      {
        case FieldKind.Bool: return body.Length == 1 && body[0] != 0 ? "true" : "false";
        case FieldKind.Int32: return body.Length == 4 ? BinaryPrimitives.ReadInt32LittleEndian(body).ToString() : "";
        case FieldKind.UInt32: return body.Length == 4 ? BinaryPrimitives.ReadUInt32LittleEndian(body).ToString() : "";
        case FieldKind.Int64: return body.Length == 8 ? BinaryPrimitives.ReadInt64LittleEndian(body).ToString() : "";
        case FieldKind.UInt64: return body.Length == 8 ? BinaryPrimitives.ReadUInt64LittleEndian(body).ToString() : "";
        case FieldKind.Float: return body.Length == 4 ? BinaryPrimitives.ReadSingleLittleEndian(body).ToString("F3") : "";
        case FieldKind.Double: return body.Length == 8 ? BinaryPrimitives.ReadDoubleLittleEndian(body).ToString("F3") : "";
        case FieldKind.Text:
        case FieldKind.Enum:
        case FieldKind.Asset:
          return Encoding.UTF8.GetString(body);

        case FieldKind.Object:
        {
          ulong id = body.Length == 8 ? BinaryPrimitives.ReadUInt64LittleEndian(body) : 0;
          SceneObject? named = id != 0 ? SceneObject.FromId(id) : null;
          return id == 0 ? "<none>" : named != null ? named.Name : "<gone>";
        }

        case FieldKind.Vec2:
        case FieldKind.Vec3:
        case FieldKind.Vec4:
        case FieldKind.Quat:
        {
          var text = new StringBuilder();
          for (int i = 0; i + 4 <= body.Length; i += 4)
          {
            text.Append(i == 0 ? "" : ", ").Append(BinaryPrimitives.ReadSingleLittleEndian(body.Slice(i)).ToString("F3"));
          }
          return text.ToString();
        }

        default: return "";
      }
    }

    /// the name of the object a field holds. asked of the engine again only when the field
    ///  holds another object or the scene has changed, since asking makes a string
    private static string ObjectText(FieldDescription d, ulong id)
    {
      ulong stamp = id ^ (Scene.Revision * 0x9E3779B97F4A7C15UL);
      if (d.ShownLength == -2 && d.ShownStamp == stamp)
      {
        return d.ShownText;
      }
      SceneObject? named = SceneObject.FromId(id);
      d.ShownLength = -2;
      d.ShownStamp = stamp;
      d.ShownText = named != null ? named.Name : "<gone>";
      return d.ShownText;
    }

    /// whether the object has a behaviour the engine calls that, by its full name or its
    ///  class's own
    private static unsafe bool HasBehavior(ulong id, string type_name)
    {
      int dot = type_name.LastIndexOf('.');
      string class_name = dot < 0 ? type_name : type_name.Substring(dot + 1);
      int count = NativeBehaviorCount(id);
      NativeBool32 enabled = false;
      NativeBool32 built = false;
      for (int i = 0; i < count; i++)
      {
        string has = Utf8Arg.Read(NativeBehaviorAt(id, i, &enabled, &built));
        if (has == type_name || has == class_name)
        {
          return true;
        }
      }
      return false;
    }
  }
}
