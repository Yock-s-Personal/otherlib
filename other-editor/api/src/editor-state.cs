using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;

namespace Other.Editor
{
  /// what a window keeps for a project between runs of the editor: values by name, in a
  ///  file of the window's own in the `.other` folder of the project's folder. nothing of
  ///  it is the project's: a project with the folder deleted opens as it did the first time
  public sealed class EditorState
  {
    private readonly Dictionary<string, string> values = new();
    private readonly Dictionary<string, List<string>> lists = new();
    private readonly string file;
    private bool changed;

    private EditorState(string file)
    {
      this.file = file;
    }

    /// the file `.other/<name>.toml` of a project's folder, read when it is there
    public static EditorState Open(string project_folder, string name)
    {
      var state = new EditorState(Path.Combine(project_folder, ".other", name + ".toml"));
      state.Read();
      return state;
    }

    public string Get(string key, string otherwise = "")
    {
      return values.TryGetValue(key, out string? value) ? value : otherwise;
    }

    public float Get(string key, float otherwise)
    {
      return values.TryGetValue(key, out string? value) && float.TryParse(value, NumberStyles.Float, CultureInfo.InvariantCulture, out float number) ? number : otherwise;
    }

    public bool Get(string key, bool otherwise)
    {
      return values.TryGetValue(key, out string? value) ? value == "true" : otherwise;
    }

    public IReadOnlyList<string> GetList(string key)
    {
      return lists.TryGetValue(key, out List<string>? list) ? list : Array.Empty<string>();
    }

    public void Set(string key, string value)
    {
      if (!values.TryGetValue(key, out string? kept) || kept != value)
      {
        values[key] = value;
        changed = true;
      }
    }

    public void Set(string key, float value) => Set(key, value.ToString("0.###", CultureInfo.InvariantCulture));
    public void Set(string key, bool value) => Set(key, value ? "true" : "false");

    public void SetList(string key, IEnumerable<string> list)
    {
      var given = new List<string>(list);
      if (lists.TryGetValue(key, out List<string>? kept) && kept.Count == given.Count && kept.TrueForAll(item => given.Contains(item)))
      {
        return;
      }
      lists[key] = given;
      changed = true;
    }

    /// writes the file when something was set since it was last written. false when it
    ///  could not be written, which is said in the log
    public bool Save()
    {
      if (!changed)
      {
        return true;
      }
      changed = false;

      var text = new StringBuilder();
      text.Append("# kept by the editor for this project. safe to delete\n");
      var keys = new List<string>(values.Keys);
      keys.Sort(StringComparer.Ordinal);
      foreach (string key in keys)
      {
        string value = values[key];
        bool bare = value == "true" || value == "false" || float.TryParse(value, NumberStyles.Float, CultureInfo.InvariantCulture, out _);
        text.Append(key).Append(" = ").Append(bare ? value : Quoted(value)).Append('\n');
      }
      keys = new List<string>(lists.Keys);
      keys.Sort(StringComparer.Ordinal);
      foreach (string key in keys)
      {
        text.Append(key).Append(" = [");
        for (int i = 0; i < lists[key].Count; i++)
        {
          text.Append(i == 0 ? " " : ", ").Append(Quoted(lists[key][i]));
        }
        text.Append(lists[key].Count == 0 ? "]\n" : " ]\n");
      }

      try
      {
        Directory.CreateDirectory(Path.GetDirectoryName(file)!);
        File.WriteAllText(file, text.ToString());
        return true;
      }
      catch (Exception e)
      {
        Core.Logger.LogWarning($"What the editor keeps in '{file}' was not written: {e.Message}");
        return false;
      }
    }

    private void Read()
    {
      string[] lines;
      try
      {
        if (!File.Exists(file))
        {
          return;
        }
        lines = File.ReadAllLines(file);
      }
      catch (Exception)
      {
        /// a file that cannot be read is as one that is not there
        return;
      }

      foreach (string line in lines)
      {
        int equals = line.IndexOf('=');
        if (equals <= 0 || line.TrimStart().StartsWith('#'))
        {
          continue;
        }
        string key = line.Substring(0, equals).Trim();
        string value = line.Substring(equals + 1).Trim();
        if (value.StartsWith('['))
        {
          var list = new List<string>();
          int at = 1;
          while (ReadQuoted(value, ref at, out string item))
          {
            list.Add(item);
          }
          lists[key] = list;
        }
        else if (value.StartsWith('"'))
        {
          int at = 0;
          if (ReadQuoted(value, ref at, out string text))
          {
            values[key] = text;
          }
        }
        else if (value.Length > 0)
        {
          values[key] = value;
        }
      }
    }

    private static string Quoted(string text)
    {
      var quoted = new StringBuilder("\"");
      foreach (char c in text)
      {
        switch (c)
        {
          case '\\': quoted.Append("\\\\"); break;
          case '"': quoted.Append("\\\""); break;
          case '\n': quoted.Append("\\n"); break;
          case '\t': quoted.Append("\\t"); break;
          default:
            if (c >= ' ')
            {
              quoted.Append(c);
            }
            break;
        }
      }
      return quoted.Append('"').ToString();
    }

    /// the next text in quotes at or after a place of a line. false when there is none
    private static bool ReadQuoted(string line, ref int at, out string text)
    {
      text = "";
      int open = line.IndexOf('"', at);
      if (open < 0)
      {
        return false;
      }

      var read = new StringBuilder();
      for (int i = open + 1; i < line.Length; i++)
      {
        char c = line[i];
        if (c == '"')
        {
          at = i + 1;
          text = read.ToString();
          return true;
        }
        if (c == '\\' && i + 1 < line.Length)
        {
          char escaped = line[++i];
          read.Append(escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped);
          continue;
        }
        read.Append(c);
      }
      return false;
    }
  }
}
