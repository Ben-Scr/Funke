using Funke;

public class WebRenderingProbe : EntityScript
{
    private int m_Frame;

    public override void OnStart()
    {
        var texture = new RenderTexture(1, 1, RenderTextureFormat.RGBA16Float);
        var buffer = new ComputeBuffer(1, 16);
        var shader = ComputeShader.Load("Shaders/Write.wgsl")!;
        shader.SetTexture("outputTex", texture);
        shader.SetBuffer("values", buffer);
        var material = GetComponent<MeshRenderer>()!.Material!;
        material.SetTexture("outputTex", texture);
        material.SetBuffer("values", buffer);
        Log.Info($"WEBRENDER pattern={shader.Dispatch(1)}");

        var limits = ComputeShader.Load("Shaders/Limits.wgsl")!;
        for (int i = 0; i < 8; ++i)
            limits.SetBuffer($"item{i}", new ComputeBuffer(1, 16));
        Log.Info($"WEBRENDER limits={limits.Dispatch(1)}");
    }

    public override void OnUpdate()
    {
        if (++m_Frame == 60) Log.Info("WEBRENDER ready");
        if (m_Frame == 240) Application.Quit();
    }
}
