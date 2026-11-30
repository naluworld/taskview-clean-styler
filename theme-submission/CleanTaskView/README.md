# Clean Task View

A subtle restyle of the Windows 11 **Task View** (the **Desktop View** /
virtual-desktops switcher you get with `Win+Tab`): rounded corners on the
window cards and desktop thumbnails, flattened borders, and a transparent
desktops bar so only the clean desktop previews show.

Unlike a standalone mod, this is a theme for **[Windows 11 Taskbar
Styler](https://windhawk.net/mods/windows-11-taskbar-styler)**, so it shares
that mod's single XAML Diagnostics connection and coexists with the rest of
your taskbar styling.

**Author**: mahtab-ali

![Clean Task View preview](screenshot.png)

## How to use

1. Install **Windows 11 Taskbar Styler** in Windhawk.
2. Open its **Settings → Advanced → Textual mode**.
3. Paste the YAML below into the settings box (merge it with your existing
   `controlStyles:` list if you already have one — keep a single
   `controlStyles:` key and append these entries under it).
4. Save. Open Task View with `Win+Tab` to see the result.

## Styles

```yaml
controlStyles:
  # Task View's own controls live in the WindowsInternal.ComposableShell.
  # Experiences.Switcher namespace. Taskbar Styler expands a bare type name to
  # Windows.UI.Xaml.Controls.<name>, so these must be fully qualified.

  # ── Window cards in Task View (the Win+Tab thumbnails) ───────────────
  #    Round the card and its resting/hover/selection backplate together
  #    so the corners never disagree, and flatten the border.
  - target: WindowsInternal.ComposableShell.Experiences.Switcher.SwitchItemListViewItem
    styles:
      - CornerRadius=8
  - target: WindowsInternal.ComposableShell.Experiences.Switcher.SwitchItemListViewItem > Grid#Root > Border#BackgroundBorder
    styles:
      - CornerRadius=8
      - BorderThickness=0
  - target: WindowsInternal.ComposableShell.Experiences.Switcher.SwitchItemThumbnailButton#ThumbnailHost > Grid#RootGrid
    styles:
      - CornerRadius=8
  - target: Border#ThumbnailBorderHighlight
    styles:
      - CornerRadius=8
      - BorderThickness=0

  # ── Virtual-desktop thumbnails in the desktops bar ───────────────────
  - target: WindowsInternal.ComposableShell.Experiences.Switcher.VirtualDesktopThumbnailButton
    styles:
      - CornerRadius=8
      - BorderThickness=0
  - target: WindowsInternal.ComposableShell.Experiences.Switcher.VirtualDesktopElementThemed > Grid#MainGrid > Border#MainBorder, WindowsInternal.ComposableShell.Experiences.Switcher.VirtualDesktopElementThemed > Grid#MainGrid > Border#BorderHighlight
    styles:
      - CornerRadius=8
  - target: WindowsInternal.ComposableShell.Experiences.Switcher.NewVirtualDesktopElementThemed > Grid#MainGrid, WindowsInternal.ComposableShell.Experiences.Switcher.NewVirtualDesktopElementThemed > Grid#MainGrid > Border#MainBorder, WindowsInternal.ComposableShell.Experiences.Switcher.NewVirtualDesktopElementThemed > Grid#MainGrid > Border#BorderHighlight
    styles:
      - CornerRadius=8

  # ── Clear the desktops-bar backplate so only the desktops show ───────
  - target: Border#VirtualDesktopBarBackground
    styles:
      - Background=Transparent
      - BorderThickness=0
      - Shadow:=
```

## Tuning for your Windows build

Task View's XAML element names change between Windows builds. If part of this
theme doesn't apply on your machine:

- In **Windows 11 Taskbar Styler**, open the **visual tree** / element
  inspector, open Task View, and find the real type name or `x:Name` of the
  element you want to style.
- Adjust the `target:` selectors above to match. A bare type such as
  `Border` is expanded to `Windows.UI.Xaml.Controls.Border`, so Task View's own
  controls need their full name (e.g.
  `WindowsInternal.ComposableShell.Experiences.Switcher.SwitchItemListViewItem`);
  `Type#Name` (e.g. `Border#VirtualDesktopBarBackground`) matches a named element.

## Notes

- Adjust `CornerRadius=8` to taste.
- To tint a card instead of leaving it as-is, add a `Background=#CC202024`
  style (AARRGGBB) to the relevant target.
