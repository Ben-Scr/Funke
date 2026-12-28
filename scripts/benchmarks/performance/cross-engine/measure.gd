extends Node

var samples := PackedInt64Array()
var frame := 0
var start := 0
var count := 0
var output := ""
var last := 0

func _ready() -> void:
    if OS.has_feature("web"):
        print("BENCH_READY ", scene_file_path, " ", get_child_count())
        set_process(false)
        return
    start = int(OS.get_environment("BENCH_WARMUP"))
    count = int(OS.get_environment("BENCH_FRAMES"))
    output = OS.get_environment("BENCH_OUT")
    samples.resize(count)
    DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
    Engine.max_fps = 0

func _process(_delta: float) -> void:
    var now := Time.get_ticks_usec()
    if frame == 2:
        get_viewport().get_texture().get_image().save_png(output + "/first.png")
    if frame > start and frame <= start + count:
        samples[frame - start - 1] = now - last
    last = now
    frame += 1
    if frame != start + count + 5:
        return
    var image := get_viewport().get_texture().get_image()
    var result := {
        "scene": scene_file_path.get_file().get_basename(), "nodes": get_child_count(),
        "frames_us": Array(samples), "version": Engine.get_version_info().string,
        "driver": RenderingServer.get_current_rendering_driver_name(),
        "adapter": RenderingServer.get_video_adapter_name(),
        "renderer": RenderingServer.get_current_rendering_method(),
        "vsync": DisplayServer.window_get_vsync_mode(), "cap": Engine.max_fps,
        "primitives": RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME),
        "calls": RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME),
        "release": OS.has_feature("release")
    }
    image.save_png(output + "/frame.png")
    var file := FileAccess.open(output + "/timings.json", FileAccess.WRITE)
    file.store_string(JSON.stringify(result))
    file.close()
    get_tree().quit()
