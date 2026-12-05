using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using Funke;
using Funke.UI;

/// <summary>Single-scene mobile router. All UI is rendered by Funke; only OS integrations use Java.</summary>
public sealed class FokusApp : EntityScript
{
    private const string Slot = "fokus-v1", Backup = "fokus-backup-v1";
    private const string Bridge = "app.fokus.mobile.FokusBridge";
    private static readonly string[] Pages = { "Home", "Library", "Edit", "Detail", "Focus", "Settings", "History" };
    private readonly Dictionary<string, Entity> entities = new();
    private readonly Dictionary<string, string> lastText = new();
    private readonly List<PressMotion> motions = new();
    private FokusData data = new();
    private string page = "Home", filter = "Alle";
    private string? selectedId, editId;
    private int libPage, taskPage, histPage, editMinutes = 25, editCategory;
    private List<Backlog> visible = new();
    private bool writeLocked, ready;
    private long toastUntil, nextTick;
    private int lastRing = -1, screenW, screenH;
    private float petTime;
    private Action? modalAction;
    private bool modalOpen;
    private class PressMotion { public RectTransform Rect = null!; public float T; }
    private static long Now => DateTimeOffset.UtcNow.ToUnixTimeMilliseconds();
    private static readonly int[] Defaults = { 5, 10, 15, 20, 25, 30, 45, 60, 90, 120 };
    private static string Clip(string? text, int limit)
    {
        string s = text ?? ""; if (s.Length <= limit) return s;
        int cut = limit - 3; if (char.IsHighSurrogate(s[cut - 1])) cut--; return s[..cut].TrimEnd() + "...";
    }
    private Entity E(string path) => entities[path];
    private T C<T>(string path) where T : Component, new() => E(path).GetComponent<T>()!;
    private void Index(Entity parent, string prefix)
    {
        foreach (Entity e in parent.GetChildren()) { string key = prefix + e.Name; entities.Add(key, e); Index(e, key + "/"); }
    }
    private void Show(string path, bool value) { var e = E(path); if (e.IsEnabled != value) e.IsEnabled = value; }
    private void Label(string path, string value)
    {
        if (lastText.TryGetValue(path, out var old) && old == value) return;
        C<TextRenderer>(path).Text = value; lastText[path] = value;
    }
    private void Img(string path, string role) => C<Image>(path).Color = Tone(role);
    private void TextTone(string path, string role) => C<TextRenderer>(path).Color = Tone(role);
    private static Vector4 Hex(string hex)
    {
        uint v = uint.Parse(hex, NumberStyles.HexNumber, CultureInfo.InvariantCulture);
        if (hex.Length == 8) return new Vector4(((v >> 24) & 255) / 255f, ((v >> 16) & 255) / 255f, ((v >> 8) & 255) / 255f, (v & 255) / 255f);
        return new Vector4(((v >> 16) & 255) / 255f, ((v >> 8) & 255) / 255f, (v & 255) / 255f, 1);
    }
    private Vector4 Tone(string role)
    {
        bool d = data.Settings.Dark;
        return Hex(role switch {
            "bg" => d ? "151A15" : "F7F6EF", "surface" => d ? "222B22" : "FFFFFF",
            "sub" => d ? "2C352C" : "EDEFE5", "outline" => d ? "3C493D" : "DCE0D5",
            "primary" => d ? "AFD39A" : "426936", "onprimary" => d ? "193512" : "FFFFFF",
            "tint" => d ? "344C2C" : "DCEBCF", "ontint" => d ? "D8F0CB" : "243C1E",
            "text" => d ? "E5EDE2" : "1B241B", "muted" => d ? "A9B6A7" : "596459",
            "danger" => d ? "FFB4AB" : "A83B31", "track" => d ? "344035" : "DFE5D7",
            "clear" => "FFFFFF00", "dim" => "000000", _ => "FFFFFF"
        });
    }
    public override void OnStart()
    {
        Index(Entity, "");
        foreach (var item in SceneMap.Buttons)
        {
            string action = item.action;
            Button b = C<Button>(item.path);
            var motion = new PressMotion { Rect = C<RectTransform>(item.path) };
            motions.Add(motion);
            b.ClickDown += _ => { if (data.Settings.Animations) { motion.T = .18f; motion.Rect.LocalScale = new Vector2(.97f, .97f); } };
            b.Clicked += _ => Handle(action);
        }
        bool recovered = false, corrupt = false;
        try
        {
            if (SaveData.TryLoad(Slot, out FokusData? saved) && FokusData.IsValid(saved)) data = saved!;
            else if (SaveData.TryLoad(Backup, out FokusData? backup) && FokusData.IsValid(backup)) { data = backup!; recovered = true; }
            else if (SaveData.Exists(Slot) || SaveData.Exists(Backup)) { writeLocked = true; corrupt = true; }
        }
        catch (Exception ex) { Log.Error("Fokus load: " + ex.Message); writeLocked = true; corrupt = true; }
        ready = true;
        Application.TargetFrameRate = 60;
        ApplyTheme();
        Show("Modal", false); Show("Toast", false);
        Navigate(data.Active != null ? "Focus" : "Home");
        if (recovered) { Save(); Toast("Sicherheitskopie wiederhergestellt."); }
        if (corrupt) Confirm("Speicher nicht lesbar", "Die vorhandenen Daten konnten nicht gelesen werden. Abbrechen bewahrt die Dateien. Zurücksetzen beginnt neu.", "Zurücksetzen", Reset);
        SyncAndroid();
    }
    private bool Save()
    {
        if (writeLocked) { Toast("Speicher geschützt. Bitte Daten zurücksetzen."); return false; }
        try
        {
            SaveData.Save(Slot, data);
            // Backup uses a separate atomic file; no plaintext is sent anywhere.
            try { SaveData.Save(Backup, data); } catch (Exception ex) { Log.Error("Fokus backup: " + ex.Message); Toast("Sicherung fehlgeschlagen."); }
            return true;
        }
        catch (Exception ex) { Log.Error("Fokus save: " + ex.Message); Toast("Nicht gespeichert. Speicher prüfen."); return false; }
    }
    private void ApplyTheme()
    {
        foreach (var t in SceneMap.Theme) { if (t.kind == "i") Img(t.path, t.role); else TextTone(t.path, t.role); }
        Vector4 bg = Tone("bg"); C<Camera3D>("Camera").ClearColor = new Color(bg.X, bg.Y, bg.Z, bg.W);
        lastRing = -1;
    }
    private void Navigate(string target)
    {
        if (target == "Focus" && data.ActiveBacklog == null) target = "Home";
        if (page == "Edit" && target != "Edit") CloseKeyboard();
        page = target;
        foreach (string p in Pages) Show(p, p == target);
        bool nav = target is "Home" or "Library" or "Settings";
        Show("Nav", nav);
        foreach (string tab in new[] { "Home", "Library", "Settings" })
        {
            Show("Nav/" + tab + "/Pill", tab == target);
            Img("Nav/" + tab + "/Icon", tab == target ? "ontint" : "muted");
            TextTone("Nav/" + tab + "/Text", tab == target ? "primary" : "muted");
        }
        Show("Pet", target == "Home" && data.Settings.Pet);
        Refresh();
    }
    private void Refresh()
    {
        switch (page)
        {
            case "Home": RefreshHome(); break;
            case "Library": RefreshLibrary(); break;
            case "Edit": RefreshEdit(); break;
            case "Detail": RefreshDetail(); break;
            case "Focus": RefreshFocus(true); break;
            case "Settings": RefreshSettings(); break;
            case "History": RefreshHistory(); break;
        }
    }
    private void RefreshHome()
    {
        long xp = data.LifetimeXp; Label("Home/PetCard/Name", "Fyn  ·  Level " + (xp / 100 + 1));
        Label("Home/PetCard/XP", $"{xp % 100} / 100 XP");
        var fill = C<RectTransform>("Home/PetCard/Fill"); fill.SizeDelta = new Vector2(896 * (xp % 100) / 100f, 17); Show("Home/PetCard/Fill", xp % 100 != 0);
        Show("Home/PetCard", data.Settings.Pet); Show("Home/PetOff", !data.Settings.Pet);
        DateTime day = DateTime.Now.Date;
        var today = data.History.Where(r => DateTimeOffset.FromUnixTimeMilliseconds(r.EndedMs).LocalDateTime.Date == day).ToList();
        Label("Home/Stats/Value", $"{today.Sum(r => (long)r.Seconds) / 60} Min.  ·  {today.Sum(r => (long)r.TasksCompleted)} Aufgaben");
        if (data.Active is { } a) { Label("Home/Start/Text", "Fokus fortsetzen"); Label("Home/Footer", Clip(data.ActiveBacklog!.Title, 43)); }
        else { Label("Home/Start/Text", "Backlog auswählen"); Label("Home/Footer", "Kein Kalender. Kein Druck."); }
    }
    private List<Backlog> Filtered() => data.Backlogs.Where(b => filter == "Alle" || b.Category == filter).ToList();
    private static int PageCount(int items, int size) => Math.Max(1, (items + size - 1) / size);
    private void RefreshLibrary()
    {
        var list = Filtered(); int pages = PageCount(list.Count, 6); libPage = Math.Clamp(libPage, 0, pages - 1);
        visible = list.Skip(libPage * 6).Take(6).ToList();
        Label("Library/Filter/Text", filter); Label("Library/PageNo", $"{libPage + 1} / {pages}");
        Show("Library/Empty", list.Count == 0); Label("Library/Empty", filter == "Alle" ? "Noch keine Backlogs.\nLege deinen ersten an." : "Keine Backlogs in dieser Kategorie.");
        for (int i = 0; i < 6; i++)
        {
            string p = "Library/Row" + i; Show(p, i < visible.Count); if (i >= visible.Count) continue;
            var b = visible[i]; Label(p + "/Name", Clip(b.Title, 20));
            Label(p + "/Info", $"{b.DoneCount}/{b.Tasks.Count} · {b.Minutes} min · {b.Category}");
            Img(p, data.Active?.BacklogId == b.Id ? "tint" : "surface");
        }
    }
    private string Form(string kind) => "Edit/" + kind + (data.Settings.Dark ? "Dark" : "Light");
    private InputField Field(string kind) => C<InputField>(Form(kind));
    private void CloseKeyboard() { foreach (string kind in new[] { "Name", "Tasks" }) foreach (string mode in new[] { "Light", "Dark" }) C<InputField>("Edit/" + kind + mode).IsFocused = false; }
    private void OpenEditor(Backlog? b)
    {
        if (b != null && data.Active?.BacklogId == b.Id) { Toast("Beende zuerst die laufende Session."); return; }
        if (b == null && data.Backlogs.Count >= 5000) { Toast("Backlog-Limit erreicht."); return; }
        editId = b?.Id; editMinutes = b?.Minutes ?? data.Settings.DefaultMinutes;
        editCategory = Math.Max(0, Array.IndexOf(FokusData.Categories, b?.Category ?? "Privat"));
        Navigate("Edit");
        foreach (string k in new[] { "Name", "Tasks" }) { Show("Edit/" + k + "Dark", data.Settings.Dark); Show("Edit/" + k + "Light", !data.Settings.Dark); }
        Field("Name").SetValue(b?.Title ?? "", false);
        Field("Tasks").SetValue(b == null ? "" : string.Join("\n", b.Tasks.Select(t => t.Text)), false);
        RefreshEdit();
    }
    private void RefreshEdit()
    {
        Label("Edit/Title", editId == null ? "Backlog erstellen" : "Backlog bearbeiten");
        Label("Edit/DurationCard/Value", editMinutes + " min"); Label("Edit/Category/Text", FokusData.Categories[editCategory]);
        Show("Edit/Delete", editId != null);
    }
    private void SaveEditor()
    {
        if (writeLocked) { Toast("Speicher geschützt. Daten zurücksetzen."); return; }
        string name = FokusData.Clean(Field("Name").Text, 100);
        var existing = data.Find(editId); string raw = Field("Tasks").Text;
        var tasks = FokusData.ParseTasks(raw, existing?.Tasks);
        if (name.Length == 0) { Toast("Bitte gib deinem Backlog einen Namen."); return; }
        if (tasks.Count == 0) { Toast("Mindestens eine Aufgabe hinzufügen."); return; }
        if (tasks.Count > 200) { Toast("Maximal 200 Aufgaben pro Backlog."); return; }
        var b = existing ?? new Backlog(); b.Title = name; b.Tasks = tasks; b.Category = FokusData.Categories[editCategory]; b.Minutes = editMinutes;
        if (existing == null) data.Backlogs.Insert(0, b);
        bool ok = Save(); filter = "Alle"; libPage = 0; Navigate("Library"); if (ok) Toast("Backlog gespeichert.");
    }
    private void Select(Backlog b)
    {
        selectedId = b.Id;
        if (data.Active?.BacklogId == b.Id) { taskPage = 0; Navigate("Focus"); }
        else Navigate("Detail");
    }
    private void RefreshDetail()
    {
        var b = data.Find(selectedId); if (b == null) { Navigate("Library"); return; }
        Label("Detail/Name", Clip(b.Title, 48)); Label("Detail/Info", $"{b.DoneCount}/{b.Tasks.Count} erledigt · {b.Category}"); Label("Detail/Card/Duration", b.Minutes + " min");
        var tasks = b.Tasks.Where(t => !t.Done).ToList();
        for (int i = 0; i < 4; i++)
        {
            string p = "Detail/Task" + i; Show(p, i < tasks.Count); if (i < tasks.Count) Label(p + "/Text", Clip(tasks[i].Text, 40));
        }
        Label("Detail/More", tasks.Count > 4 ? $"+ {tasks.Count - 4} weitere Aufgaben" : b.IsComplete ? "Alles erledigt. Wiederverwenden?" : "");
        Label("Detail/Start/Text", b.IsComplete ? "Neu beginnen" : "Fokus starten");
    }
    private void StartFocus()
    {
        if (writeLocked) { Toast("Speicher geschützt. Daten zurücksetzen."); return; }
        var b = data.Find(selectedId); if (b == null) return;
        if (data.Active != null) { Confirm("Eine Session läuft bereits", "Du kannst immer nur einen Backlog fokussieren. Kehre zur aktiven Session zurück.", "Fortsetzen", () => Navigate("Focus")); return; }
        if (b.IsComplete) { Confirm("Checkliste neu starten?", "Alle Häkchen dieses Backlogs werden zurückgesetzt. Der bisherige Verlauf bleibt erhalten.", "Neu beginnen", () => { foreach (var t in b.Tasks) t.Done = false; Begin(b); }); return; }
        Begin(b);
    }
    private void Begin(Backlog b)
    {
        if (!data.Start(b, Now)) return;
        taskPage = 0; lastRing = -1; Save(); Navigate("Focus"); SyncAndroid();
    }
    private void RefreshFocus(bool tasks)
    {
        var b = data.ActiveBacklog; var a = data.Active; if (b == null || a == null) { Navigate("Home"); return; }
        long now = Now; int remaining = a.Seconds(now); int mins = remaining / 60;
        Label("Focus/Time", $"{mins:00}:{remaining % 60:00}");
        Label("Focus/Status", a.Expired(now) ? "Zeit abgelaufen" : a.Paused ? "Pausiert" : "Fokus läuft");
        Show("Focus/Pause", !a.Expired(now)); Show("Focus/Extend", a.Expired(now));
        Label("Focus/Pause/Text", a.Paused ? "Weiter" : "Pause");
        int ring = (int)Math.Ceiling(72.0 * a.Remaining(now) / a.BudgetMs); ring = Math.Clamp(ring, 0, 72);
        if (ring != lastRing) { for (int i = 0; i < 72; i++) Img("Focus/RingDot" + i, i < ring ? "primary" : "track"); lastRing = ring; }
        if (!tasks) return;
        Label("Focus/Name", Clip(b.Title, 43)); Label("Focus/Counter", $"{b.DoneCount} / {b.Tasks.Count} Aufgaben erledigt");
        int pages = PageCount(b.Tasks.Count, 4); taskPage = Math.Clamp(taskPage, 0, pages - 1); Label("Focus/TaskPage", $"{taskPage + 1} / {pages}");
        for (int i = 0; i < 4; i++)
        {
            int index = taskPage * 4 + i; string p = "Focus/Task" + i; Show(p, index < b.Tasks.Count); if (index >= b.Tasks.Count) continue;
            var t = b.Tasks[index]; Label(p + "/Text", Clip(t.Text, 38)); Show(p + "/Check", t.Done); Img(p + "/CheckBg", t.Done ? "tint" : "outline"); TextTone(p + "/Text", t.Done ? "muted" : "text");
        }
    }
    private void Finish()
    {
        if (data.Active == null) return;
        var record = data.Finish(Now); bool ok = Save(); SyncAndroid(); Navigate("Home");
        if (record != null && ok) Toast($"Session gespeichert · +{record.Xp} XP");
    }
    private void RefreshSettings()
    {
        var s = data.Settings;
        Label("Settings/Theme/Value", s.Dark ? "Dunkel" : "Hell"); Label("Settings/Anim/Value", s.Animations ? "An" : "Aus");
        Label("Settings/Pet/Value", s.Pet ? "An" : "Aus"); Label("Settings/Default/Value", s.DefaultMinutes + " min");
        Label("Settings/Notify/Value", s.Notifications ? "An" : "Aus"); Label("Settings/Awake/Value", s.KeepAwake ? "An" : "Aus");
    }
    private void RefreshHistory()
    {
        Label("History/Total/Value", $"{data.LifetimeSeconds / 60} Min."); int pages = PageCount(data.History.Count, 6); histPage = Math.Clamp(histPage, 0, pages - 1);
        Label("History/PageNo", $"{histPage + 1} / {pages}"); Show("History/Empty", data.History.Count == 0);
        for (int i = 0; i < 6; i++)
        {
            int index = histPage * 6 + i; string p = "History/Row" + i; Show(p, index < data.History.Count); if (index >= data.History.Count) continue;
            var r = data.History[index]; Label(p + "/Name", Clip(r.Title, 37));
            string date = DateTimeOffset.FromUnixTimeMilliseconds(r.EndedMs).LocalDateTime.ToString("dd.MM.yyyy", CultureInfo.InvariantCulture);
            Label(p + "/Info", $"{date}  ·  {r.Seconds / 60} min  ·  {r.TasksCompleted} Aufgaben");
        }
    }
    private void Confirm(string title, string body, string action, Action callback)
    {
        CloseKeyboard(); modalOpen = true; modalAction = callback;
        Label("Modal/Card/Title", title); Label("Modal/Card/Body", body); Label("Modal/Card/Confirm/Text", action); Show("Modal", true);
    }
    private void Dismiss(bool confirm)
    {
        Action? cb = modalAction; modalAction = null; modalOpen = false; Show("Modal", false); if (confirm) cb?.Invoke();
    }
    private void Toast(string message) { if (!ready) return; Label("Toast/Text", message); toastUntil = Now + 3000; Show("Toast", true); }
    private void Reset()
    {
        data = new FokusData(); writeLocked = false; filter = "Alle"; libPage = taskPage = histPage = 0; selectedId = editId = null;
        bool ok = Save(); SyncAndroid(); ApplyTheme(); Navigate("Home"); if (ok) Toast("Lokale Daten zurückgesetzt.");
    }
    private void Back()
    {
        if (modalOpen) { Dismiss(false); return; }
        if (page == "Edit")
        {
            if (Field("Name").IsFocused || Field("Tasks").IsFocused) { CloseKeyboard(); return; }
            Confirm("Änderungen verwerfen?", "Nicht gespeicherte Änderungen gehen verloren.", "Verwerfen", () => Navigate("Library")); return;
        }
        if (page == "History") { Navigate("Settings"); return; }
        if (page == "Detail") { Navigate("Library"); return; }
        if (page != "Home") Navigate("Home");
    }
    private void Handle(string action)
    {
        if (!ready) return;
        if (modalOpen && action != "cancelmodal" && action != "confirmmodal") return;
        if (action.StartsWith("open:") || action.StartsWith("edit:"))
        {
            int i = int.Parse(action[(action.IndexOf(':') + 1)..], CultureInfo.InvariantCulture);
            if (i < visible.Count) { if (action.StartsWith("open:")) Select(visible[i]); else OpenEditor(visible[i]); }
            return;
        }
        if (action.StartsWith("taskinfo:"))
        {
            var backlog = data.ActiveBacklog; if (backlog == null) return;
            int i = taskPage * 4 + int.Parse(action[9..], CultureInfo.InvariantCulture);
            if (i < backlog.Tasks.Count) { var task = backlog.Tasks[i]; Confirm("Aufgabe", task.Text, task.Done ? "Öffnen" : "Erledigt", () => { task.Done = !task.Done; Save(); RefreshFocus(true); }); }
            return;
        }
        if (action.StartsWith("task:"))
        {
            var b = data.ActiveBacklog; if (b == null) return;
            int i = taskPage * 4 + int.Parse(action[5..], CultureInfo.InvariantCulture);
            if (i < b.Tasks.Count) { b.Tasks[i].Done = !b.Tasks[i].Done; Save(); RefreshFocus(true); if (b.IsComplete) Toast("Alle Aufgaben erledigt. Du kannst beenden."); }
            return;
        }
        switch (action)
        {
            case "home": Navigate("Home"); break;
            case "beginflow": Navigate(data.Active != null ? "Focus" : "Library"); break;
            case "library":
                if (page == "Edit") { Back(); break; }
                Navigate("Library"); break;
            case "settings": Navigate("Settings"); break;
            case "new": OpenEditor(null); break;
            case "filter": { var filters = new[] { "Alle" }.Concat(FokusData.Categories).ToArray(); filter = filters[(Array.IndexOf(filters, filter) + 1) % filters.Length]; libPage = 0; RefreshLibrary(); break; }
            case "libprev": libPage--; RefreshLibrary(); break;
            case "libnext": libPage++; RefreshLibrary(); break;
            case "durminus": editMinutes = Math.Max(5, editMinutes - 5); RefreshEdit(); break;
            case "durplus": editMinutes = Math.Min(120, editMinutes + 5); RefreshEdit(); break;
            case "category": editCategory = (editCategory + 1) % FokusData.Categories.Length; RefreshEdit(); break;
            case "save": SaveEditor(); break;
            case "delete":
                if (data.Find(editId) is { } del && data.Active?.BacklogId != del.Id) Confirm("Backlog löschen?", "Aufgaben werden entfernt. Frühere Sessions bleiben im Verlauf erhalten.", "Löschen", () => { data.Backlogs.Remove(del); Save(); Navigate("Library"); }); break;
            case "editdetail": OpenEditor(data.Find(selectedId)); break;
            case "start": StartFocus(); break;
            case "pause":
                if (data.Active is { } a) { if (a.Paused) a.Resume(Now); else a.Pause(Now); Save(); SyncAndroid(); RefreshFocus(false); } break;
            case "extend":
                if (data.Active is { } ex) { if (ex.Extend(Now)) { Save(); SyncAndroid(); RefreshFocus(false); } else Toast("Maximale Sessiondauer erreicht."); } break;
            case "finish":
                if (data.ActiveBacklog is { } b) { if (b.IsComplete) Finish(); else Confirm("Session beenden?", "Offene Aufgaben bleiben im Backlog. Dein bisheriger Fortschritt wird gespeichert.", "Beenden", Finish); } break;
            case "taskprev": taskPage--; RefreshFocus(true); break;
            case "tasknext": taskPage++; RefreshFocus(true); break;
            case "theme": data.Settings.Dark = !data.Settings.Dark; Save(); ApplyTheme(); Navigate("Settings"); break;
            case "animations": data.Settings.Animations = !data.Settings.Animations; Save(); RefreshSettings(); break;
            case "pet": data.Settings.Pet = !data.Settings.Pet; Save(); RefreshSettings(); break;
            case "default": { int i = Array.IndexOf(Defaults, data.Settings.DefaultMinutes); data.Settings.DefaultMinutes = Defaults[(i + 1) % Defaults.Length]; Save(); RefreshSettings(); break; }
            case "notifications":
                data.Settings.Notifications = !data.Settings.Notifications;
                if (data.Settings.Notifications && AndroidBridge.IsAvailable) Application.RequestPermission("android.permission.POST_NOTIFICATIONS");
                Save(); SyncAndroid(); RefreshSettings();
                if (data.Settings.Notifications) Toast(AndroidBridge.IsAvailable ? "Android-Benachrichtigungen erlauben." : "Nur in Android-Builds verfügbar."); break;
            case "awake": data.Settings.KeepAwake = !data.Settings.KeepAwake; Save(); SyncAndroid(); RefreshSettings(); break;
            case "history": histPage = 0; Navigate("History"); break;
            case "histprev": histPage--; RefreshHistory(); break;
            case "histnext": histPage++; RefreshHistory(); break;
            case "reset": Confirm("Alle Daten zurücksetzen?", "Backlogs, Sessions, XP und Einstellungen werden dauerhaft gelöscht.", "Zurücksetzen", Reset); break;
            case "cancelmodal": Dismiss(false); break;
            case "confirmmodal": Dismiss(true); break;
        }
    }
    private void SyncAndroid()
    {
        if (!AndroidBridge.IsAvailable) return;
        long now = Now; var a = data.Active;
        bool running = a != null && a.Running(now);
        AndroidBridge.Call(Bridge, "screen", data.Settings.KeepAwake && running ? "1" : "0");
        if (data.Settings.Notifications && running)
            AndroidBridge.Call(Bridge, "schedule", a!.DeadlineMs.ToString(CultureInfo.InvariantCulture));
        else if (data.Settings.Notifications && a != null && a.Expired(now))
            AndroidBridge.Call(Bridge, "complete", a.DeadlineMs.ToString(CultureInfo.InvariantCulture));
        else AndroidBridge.Call(Bridge, "cancel");
    }
    public override void OnUpdate()
    {
        if (!ready) return;
        long now = Now;
        if (Input.GetKeyDown(KeyCode.Escape)) Back();
        if (toastUntil > 0 && now >= toastUntil) { Show("Toast", false); toastUntil = 0; }
        float dt = Math.Clamp(Time.DeltaTime, 0, .1f);
        if (Application.ScreenWidth != screenW || Application.ScreenHeight != screenH)
        {
            screenW = Application.ScreenWidth; screenH = Application.ScreenHeight;
            if (screenW > 0 && screenH > 0) C<Camera3D>("Camera").OrthographicSize = 5f * Math.Max(1f, (float)screenH / screenW / (1920f / 1080f));
        }
        foreach (var m in motions)
        {
            if (m.T <= 0) continue;
            m.T = Math.Max(0, m.T - dt); float scale = data.Settings.Animations ? 1f - .03f * (m.T / .18f) : 1f;
            m.Rect.LocalScale = new Vector2(scale, scale);
            if (!data.Settings.Animations) m.T = 0;
        }
        if (page == "Home" && data.Settings.Pet)
        {
            if (data.Settings.Animations)
            {
                petTime += dt; var head = C<Transform3D>("Pet/HeadRig");
                head.Rotation = new Vector3(2f * MathF.Sin(petTime * 1.5f), 5f * MathF.Sin(petTime * .85f), 2f * MathF.Sin(petTime * 1.1f));
                C<Transform3D>("Pet").Rotation = new Vector3(0, -12 + 5 * MathF.Sin(petTime * .7f), 0);
                float blink = MathF.Abs(petTime % 5.2f - 4.9f) < .085f ? .025f : .2f;
                C<Transform3D>("Pet/HeadRig/EyeL").Scale = new Vector3(.14f, blink, .12f); C<Transform3D>("Pet/HeadRig/EyeR").Scale = new Vector3(.14f, blink, .12f);
                Show("Pet/HeadRig/GlintL", blink > .1f); Show("Pet/HeadRig/GlintR", blink > .1f);
            }
            else
            {
                C<Transform3D>("Pet/HeadRig").Rotation = new Vector3(0, 0, 0);
                C<Transform3D>("Pet").Rotation = new Vector3(0, -12, 0);
                C<Transform3D>("Pet/HeadRig/EyeL").Scale = new Vector3(.14f, .2f, .12f); C<Transform3D>("Pet/HeadRig/EyeR").Scale = new Vector3(.14f, .2f, .12f);
                Show("Pet/HeadRig/GlintL", true); Show("Pet/HeadRig/GlintR", true);
            }
        }
        if (now < nextTick) return; nextTick = now + 200;
        if (data.Active is { } a && a.Expired(now) && !a.ExpiryHandled)
        {
            a.ExpiryHandled = true; Save(); SyncAndroid(); Toast("Fokuszeit vorbei. Beenden oder verlängern.");
        }
        if (page == "Focus") RefreshFocus(false);
    }
}
