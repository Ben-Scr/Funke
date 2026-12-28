---
title: Pause menu
group: Interface and saving
order: 120
summary: Escape pauses the game and opens a menu with Resume and Quit buttons.
---
A pause screen that stops game time and gives the mouse back. It restores both when the menu closes or the scene changes.

## Set it up

1. Create a UI Panel named Pause Panel.
2. Add two UI Buttons to it, Resume and Quit.
3. Create an empty entity outside the panel and add the script below. It must stay enabled, so do not put it on the panel.
4. Drag the panel and both buttons into its fields.

```csharp PauseMenu.cs
using Funke;
using Funke.UI;

public class PauseMenu : EntityScript
{
    public Entity? Panel;
    public Button? ResumeButton;
    public Button? QuitButton;

    private bool m_Paused;
    private float m_TimeScale = 1f;
    private CursorMode m_CursorMode;
    private bool m_CursorVisible;

    public override void OnStart() => ShowPanel(false);

    public override void OnEnable()
    {
        if (ResumeButton != null) ResumeButton.Clicked += OnResume;
        if (QuitButton != null) QuitButton.Clicked += OnQuit;
    }

    public override void OnDisable()
    {
        if (ResumeButton != null) ResumeButton.Clicked -= OnResume;
        if (QuitButton != null) QuitButton.Clicked -= OnQuit;
        RestoreGame();                          // never leave the game frozen
    }

    public override void OnUpdate()
    {
        if (!Input.GetKeyDown(KeyCode.Escape) && !Input.GetGamepadButtonDown(GamepadButton.Start)) return;

        if (m_Paused) Resume();
        else Pause();
    }

    public void Pause()
    {
        if (m_Paused) return;
        m_Paused = true;

        m_TimeScale = Time.TimeScale;
        m_CursorMode = Cursor.Mode;
        m_CursorVisible = Cursor.Visible;

        Time.TimeScale = 0f;
        Cursor.Mode = CursorMode.Default;
        ShowPanel(true);
    }

    public void Resume()
    {
        if (!m_Paused) return;
        RestoreGame();
        ShowPanel(false);
    }

    private void RestoreGame()
    {
        if (!m_Paused) return;
        m_Paused = false;
        Time.TimeScale = m_TimeScale;
        if (m_CursorVisible || m_CursorMode == CursorMode.Locked) Cursor.Mode = m_CursorMode;
        else Cursor.Visible = false;
    }

    private void ShowPanel(bool visible)
    {
        if (Panel != null && Panel) Panel!.IsEnabled = visible;
    }

    private void OnResume(Button button) => Resume();

    private void OnQuit(Button button) => Application.Quit();
}
```

## How it works

- With `Time.TimeScale` at 0, `Time.DeltaTime` is 0 and physics stops. `OnUpdate` still runs, which is how Escape can close the menu.
- Scripts that react to input should return early while `Time.TimeScale` is 0, or clicks on the menu also fire weapons.
- Animate the menu with `Time.UnscaledDeltaTime`, because `WaitForSeconds` never ends while paused.
- The previous time scale is restored, so pausing during slow motion does not cancel it.

## Make it yours

- Add a Slider that sets `Audio.MasterVolume`.
- Call `Pause` from `OnFocusChanged` when `focused` is false.
- Replace `Application.Quit` with a load of your main menu scene.
