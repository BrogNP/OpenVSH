# Signing in to PSN

## From the XMB

Row `x-xmb/xmlnpsignup` with `info` = `regcam_reg` is Sign Up, Sign In or Account Management. `explore_plugin` `0x182E04` picks the plugin that pushing it needs, and `0x184B0C` starts it once it is loaded.

| Row | Plugin | Here |
|---|---|---|
| Sign In: the user has an account | `npsignin_plugin`, module `0x23` | Done |
| Sign Up: no account | `regcam_plugin`, module `0x22` | Logged only |
| Account Management: signed in | `regcam_plugin` | Logged only |

A user has an account if `loginid` in the registry is not empty. With `--sample-friends` everyone has one, and any sign-in ID and password will do.

When the state changes, PlayStation Network and Friends are read again and the same row keeps the focus. **[I]** The console does this through its own notifications, which have not been traced.

## The page (`npsignin_plugin`)

- An edit box draws its frame around the box of its text, wherever the anchor puts that (vsh.elf `0x3E95DC`, `PafTextGetAnchoredOrigin`). Here the ID is above its position and the password below it.
- The words of Sign In are at 0.25 until both boxes have text (`0x7370`, `0x511C`). The button can have the focus before that, but does nothing.
- "Signing in" starts its lines at the same place and centres them together: anchor 3, alignment 1, 11 between the lines (`grid[0x9FF]`, `0x5C58`). It also sets style `0x13` to `0x20`, which has not been traced.
- Page events are in the table at `0x1C3E8`.

## Buttons with images

`tex_button`, `tex_button_shadow` and `tex_button_focus` are at `0x58`, `0x60` and `0x68` of the resource. A button with a shadow gets another appearance (`0xB90FF595` of paf, drawn at vsh.elf `0x3E863C`), which draws in this order:

1. The shadow, at `grid[0xE9]`, `grid[0xEA]`, with blend 9. It is stretched whole.
2. The image, cut in three across (style `0x22` = 1).
3. The focus image, which pulses. The words then have no glow of their own.
4. The words.

The plugin sizes the button once its words are known: their width + 40, and 60 tall (`grid[0xA02]`, `grid[0xA03]` in `0x5448`). OK on the page for a new user is the same, with `grid[0x1CC]` and `grid[0x1CD]` (`user_plugin` `0x2E1C`).

## Not done

- Forgot your password?, which opens a page of Sony's in the browser.
- `regcam_plugin`: making an account and managing it.
