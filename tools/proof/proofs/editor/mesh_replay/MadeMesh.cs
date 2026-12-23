using Other;
using Other.Core;

/// makes a mesh when the scene starts and gives it to its own object: a spike of four
///  sides on a square floor. the proof puts it in its copy of the stress project
public class MadeMesh : SceneBehavior
{
  protected override void OnStart()
  {
    if (!HasComponent<RenderComponent>())
    {
      AddComponent<RenderComponent>();
    }

    var mesh = new Mesh("proof-spike");
    Vec3 top = new Vec3(0f, 1.5f, 0f);
    Vec3[] corners =
    {
      new Vec3(-0.5f, 0f, 0.5f), new Vec3(0.5f, 0f, 0.5f), new Vec3(0.5f, 0f, -0.5f), new Vec3(-0.5f, 0f, -0.5f),
    };
    for (int side = 0; side < 4; ++side)
    {
      Triangle(mesh, corners[side], corners[(side + 1) % 4], top);
    }
    Triangle(mesh, corners[0], corners[3], corners[2]);
    Triangle(mesh, corners[0], corners[2], corners[1]);
    mesh.RecalculateNormals();

    RenderComponent render = GetComponent<RenderComponent>();
    render.Model = mesh;
    render.Material = "MATERIAL";
    Logger.Log($"made mesh: {mesh.VertexCount} vertices");
  }

  /// a triangle with corners of its own, so that each side is flat
  private static void Triangle(Mesh mesh, Vec3 a, Vec3 b, Vec3 c)
  {
    int first = mesh.VertexCount;
    mesh.AddVertex(a);
    mesh.AddVertex(b);
    mesh.AddVertex(c);
    mesh.AddIndices(first, first + 1, first + 2);
  }
}
