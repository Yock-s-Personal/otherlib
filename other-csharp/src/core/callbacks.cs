using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using OtherCsBindings;

namespace Other
{
  /// a static method a script marked with [CallbackBinding], by the name it was given
  public sealed class Callback
  {
    public string Name { get; }
    public MethodInfo Method { get; }

    internal Callback(string name, MethodInfo method)
    {
      Name = name;
      Method = method;
    }

    /// whether it is called with arguments of exactly those types, in that order
    public bool Takes(params Type[] types)
    {
      ParameterInfo[] parameters = Method.GetParameters();
      if (parameters.Length != types.Length)
      {
        return false;
      }
      for (int i = 0; i < types.Length; i++)
      {
        if (parameters[i].ParameterType != types[i])
        {
          return false;
        }
      }
      return true;
    }
  }

  /// the methods the loaded script assemblies marked with [CallbackBinding]: what a hook of
  ///  the engine's, such as an edge of the scene graph, can be given by name
  public static class Callbacks
  {
    /// kept per assembly, and let go with it: a method that is held keeps its assembly in
    ///  memory after it is unloaded
    private static readonly ConditionalWeakTable<Assembly, List<Callback>> by_assembly = new();
    private const string kAttribute = "Other.CallbackBindingAttribute";

    static Callbacks()
    {
      ScriptAssemblies.Unloading += assembly => by_assembly.Remove(assembly);
    }

    /// every marked method, in no order. a method marked with two names is there twice
    public static List<Callback> All()
    {
      var all = new List<Callback>();
      foreach (Assembly assembly in ScriptAssemblies.All)
      {
        all.AddRange(Of(assembly));
      }
      return all;
    }

    /// the method marked with that name. null when there is none
    public static Callback? Find(string name)
    {
      foreach (Assembly assembly in ScriptAssemblies.All)
      {
        foreach (Callback callback in Of(assembly))
        {
          if (callback.Name == name)
          {
            return callback;
          }
        }
      }
      return null;
    }

    private static List<Callback> Of(Assembly assembly)
    {
      return by_assembly.GetValue(assembly, Read);
    }

    private static List<Callback> Read(Assembly assembly)
    {
      var found = new List<Callback>();
      Type[] types;
      try
      {
        types = assembly.GetTypes();
      }
      catch (ReflectionTypeLoadException e)
      {
        types = Array.FindAll(e.Types, type => type != null)!;
      }

      const BindingFlags kStatic = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;
      foreach (Type type in types)
      {
        foreach (MethodInfo method in type.GetMethods(kStatic))
        {
          /// read as it was written, without making the attribute: making one takes
          ///  memory of the engine's that nothing gives back
          foreach (CustomAttributeData written in method.CustomAttributes)
          {
            if (written.AttributeType.FullName == kAttribute && written.ConstructorArguments.Count == 1 &&
                written.ConstructorArguments[0].Value is string name && name.Length > 0)
            {
              found.Add(new Callback(name, method));
            }
          }
        }
      }
      return found;
    }
  }
}
