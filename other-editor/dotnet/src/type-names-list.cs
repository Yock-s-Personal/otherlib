using System;
using Other.Core;
using Other.UI;

namespace Other.Editor
{
  /// the Project window's list of the type names more than one script assembly has: what
  ///  each means, by the project's answer or by the rule, and a way to choose again
  public static class TypeNamesList
  {
    private const string kChoice = "##type-name-choice";
    private static readonly Vec4 kErrorRed = new Vec4(230f / 255f, 51f / 255f, 51f / 255f, 1f);

    /// made again only when a type or an answer comes or goes
    private static bool read;
    private static ulong seen_stamp;
    private static SharedTypeName[] shared = Array.Empty<SharedTypeName>();
    private static (string Name, string Assembly)[] kept = Array.Empty<(string, string)>();
    private static string choosing = "";
    private static string refusal = "";

    public static void Render()
    {
      ulong stamp = TypeNames.Stamp;
      if (!read || stamp != seen_stamp)
      {
        read = true;
        seen_stamp = stamp;
        shared = TypeNames.Shared();
        kept = TypeNames.Kept();
      }
      if (shared.Length == 0 && kept.Length == 0)
      {
        return;
      }

      UIWidgets.SeparatorText("Type Names");
      bool open = false;
      for (int i = 0; i < shared.Length; i++)
      {
        SharedTypeName name = shared[i];
        UIWidgets.PushID(i);
        bool answered = name.Answer.Length > 0;
        string means = answered ? $"the one in {name.Answer}" : $"the one in {name.Holders[0].Assembly}, by the rule";
        UIWidgets.Text($"{name.Name} ({name.Kind}): {means}");
        UIWidgets.SameLine();
        if (UIWidgets.SmallButton(answered ? "Choose Again" : "Choose"))
        {
          choosing = name.Name;
          refusal = "";
          open = true;
        }
        UIWidgets.PopID();
      }

      /// an answer for a name that one assembly has now, or none: it is kept and not used
      for (int i = 0; i < kept.Length; i++)
      {
        if (Array.Exists(shared, name => name.Name == kept[i].Name))
        {
          continue;
        }
        UIWidgets.PushID(shared.Length + i);
        UIWidgets.TextDisabled($"{kept[i].Name}: the one in {kept[i].Assembly} (not in two assemblies now)");
        UIWidgets.SameLine();
        if (UIWidgets.SmallButton("Forget"))
        {
          refusal = TypeNames.Forget(kept[i].Name);
        }
        UIWidgets.PopID();
      }

      if (open)
      {
        UIWidgets.OpenPopup(kChoice);
      }
      RenderChoice();
      if (refusal.Length > 0)
      {
        UIWidgets.TextColored(kErrorRed, refusal);
      }
    }

    private static void RenderChoice()
    {
      if (!UIWidgets.BeginPopup(kChoice))
      {
        return;
      }

      SharedTypeName? name = Array.Find(shared, one => one.Name == choosing);
      if (name == null)
      {
        UIWidgets.CloseCurrentPopup();
        UIWidgets.EndPopup();
        return;
      }

      UIWidgets.Text($"{name.Name}  ({name.Kind})");
      if (TypeNamesPrompt.ChoiceButtons(name, out string assembly))
      {
        if (assembly.Length == 0)
        {
          /// the rule was chosen: the prompt does not ask about the name at once
          TypeNamesPrompt.LeaveToRule(name.Name);
        }
        refusal = TypeNames.Choose(name.Name, assembly);
        UIWidgets.CloseCurrentPopup();
      }
      UIWidgets.EndPopup();
    }
  }
}
