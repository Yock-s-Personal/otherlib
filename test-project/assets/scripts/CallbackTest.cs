using Other;

namespace Testing
{
  public class CallbackTest
  {
    [CallbackBinding("Test.Callback")]
    public static void TestCallback()
    {
      Debug.Log("TestCallback invoked!");
    }

    [CallbackBinding("Test.Callback.2")]
    public static void TestCallback2()
    {
      Debug.Log("TestCallback2 invoked!");
    }

    [CallbackBinding("Test.Callback.3")]
    public static void TestCallback3()
    {
      Debug.Log("TestCallback3 invoked!");
    }
  }
}