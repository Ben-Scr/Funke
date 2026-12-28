"""Build the separate pair of .NET 10 players using the official Godot .NET editor."""
import argparse
from pathlib import Path
import subprocess
from xml.sax.saxutils import quoteattr

# Both scripts update a cached transform, moving right and back every two seconds.
# Funke uses world units. Godot 2D uses pixels. Keep the same code for the phase.
UPDATE = """
        tick = (tick + 1) % 100;
        float offset = (tick <= 50 ? tick : 100 - tick) * 0.2f;
        Vector2 position = TRANSFORMPosition;
        position.X = origin + offset * UNIT;
        TRANSFORMPosition = position;
    }
}
"""


def sources(f, g, traffic=False):
    (f/"Assets/Scripts").mkdir(parents=True)
    for name in (["Mover", "Traffic"] if traffic else ["Mover"]):
        car = name == "Traffic"
        transform = "Transform3D" if car else "Transform2D"
        node = "MeshInstance3D" if car else "Sprite2D"
        axis = "Z" if car else "X"
        update = UPDATE if not car else """
        tick = (tick + 1) % 200;
        Vector3 position = TRANSFORMPosition;
        position.Z = origin + 0.21f * System.MathF.Sin(tick * 0.0314159265f);
        TRANSFORMPosition = position;
    }
}
"""
        (f/f"Assets/Scripts/{name}.cs").write_text(f"""using Funke;
public class {name} : EntityScript
{{
    private {transform} pose;
    private float origin;
    private int tick;
    public override void OnStart()
    {{
        pose = Entity.{transform};
        origin = pose.Position.{axis};
    }}
    public override void OnUpdate()
    {{""" + update.replace("TRANSFORM","pose.").replace("UNIT","(1f / 72f)"))
        (g/f"{name}.cs").write_text(f"""using Godot;
public partial class {name} : {node}
{{
    private float origin;
    private int tick;
    public override void _Ready() => origin = Position.{axis};
    public override void _Process(double delta)
    {{""" + update.replace("TRANSFORM","").replace("UNIT","1f"))
    (f/"EngineComparison.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>
  </PropertyGroup>
  <ItemGroup>
    <Reference Include="Funke-ScriptCore"><HintPath>$(CorePath)</HintPath></Reference>
  </ItemGroup>
</Project>""")
    (g/"EngineComparison.csproj").write_text("""<Project Sdk="Godot.NET.Sdk/4.8.0">
  <PropertyGroup>
    <TargetFramework>net10.0</TargetFramework>
    <EnableDynamicLoading>true</EnableDynamicLoading>
    <RuntimeFrameworkVersion>10.0.16</RuntimeFrameworkVersion>
  </PropertyGroup>
</Project>""")


def build(scenes, runtime, editor, template, output):
    f,g = scenes/"funke", scenes/"godot"
    output.mkdir(parents=True,exist_ok=False)
    (output/"windows").mkdir()
    source = editor.parent/"GodotSharp/Tools/nupkgs"
    (g/"NuGet.Config").write_text(f"""<configuration><packageSources>
    <add key="GodotLocal" value={quoteattr(str(source))} />
    </packageSources></configuration>""")
    project = g/"project.godot"
    config = project.read_text()
    if "[dotnet]" not in config:
        project.write_text(config.replace('[application]', '[application]\nconfig/features=PackedStringArray("4.8", "C#")')
                           + '\n[dotnet]\nproject/assembly_name="EngineComparison"\n')
    (g/"export_presets.cfg").write_text(f"""[preset.0]
name="windows"
platform="Windows Desktop"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
script_export_mode=2
[preset.0.options]
custom_template/release="{template.as_posix()}"
application/modify_resources=false
binary_format/embed_pck=false
binary_format/architecture="x86_64"
dotnet/include_scripts_content=false
""")
    with (output/"build.log").open("wb") as stream:
        def run(*cmd):
            subprocess.run(cmd, stdout=stream, stderr=subprocess.STDOUT, check=True, timeout=240, cwd=g)
        run("dotnet","build",f/"EngineComparison.csproj","-c","Release", f"-p:CorePath={runtime.parent/'Funke-ScriptCore.dll'}")
        if not (g/"EngineComparison.sln").exists():
            run("dotnet","new","sln","--format","sln","-n","EngineComparison")
            run("dotnet","sln","EngineComparison.sln","add","EngineComparison.csproj")
        run("dotnet","build",g/"EngineComparison.csproj","-p:NuGetAudit=false")
        run(editor,"--headless","--path",g,"--export-release","windows",output/"windows/godot.exe")
    if b"ERROR:" in (output/"build.log").read_bytes():
        raise RuntimeError(f"Godot reported export errors in {output/'build.log'}")
    for path in (output/"windows/godot.exe",output/"windows/godot.pck",f/"bin/Release/EngineComparison.dll"):
        if not path.is_file():
            raise FileNotFoundError(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for arg in ("scenes","runtime","editor","template","output"):
        parser.add_argument(arg, type=lambda s: Path(s).resolve())
    args = parser.parse_args()
    build(**vars(args))
