Valis II X68000 Recomp @V2_VERSION@
================================

Mugen Senshi Valis II (Telenet, 1989), the Sharp X68000 version, recompiled
to run natively on Windows.

This folder was made from its owner's own disk images: it holds the game's
data and code translated from it, for that owner's use only. Do not pass it
on.


Starting
--------

Run valis2.exe. It opens on its menu:

  Start the game    the game, with the settings below
  Music mode        the game's own music mode
  Settings          gameplay, language, opening, volume, display
  Cheats            the game's own developer functions: a game started at
                    one of its six acts, or every weapon, suit and magic at
                    each new game (Full equipment)
  Quit

During a game, Esc or Backspace (Back on a gamepad) opens the menu over it,
the game waiting behind: go on, change the gameplay, the volume or the
display, return to the main menu (the game ends) or quit. The game also waits
while its window is not in front.

Settings, kept from one launch to the next:

  Gameplay          Enhanced (Yuko's jumps, the enemies, the view: see
                    below) or Classic (the game's own play); it applies at
                    once, even during a game
  Language          the language of the texts and of the subtitles of the
                    opening and the ending (English; Japanese: the original
                    texts, no subtitles; another one when its folder is in
                    lang/)
  Opening           played, or skipped
  Volume            0 to 100 %
  Display           window or fullscreen (also F11, or Alt+Enter)

The language and the opening apply to the next game: they are only in the
settings of the start menu.

Nothing is waited for that only stood for the slowness of the machine: the
game loads at once, never asks for a disk, and runs on at full speed through
the moments with nothing to see or hear.


Playing
-------

Keyboard:

  arrow keys        move (the numeric keypad too: 1, 3, 7, 9 for diagonals)
  up                jump (keypad 7 or 9: to a side)
  down              crouch
  Space, X          attack
  Z                 magic (the power of the item equipped)
  Enter             the equipment screen (the game waits meanwhile)
  Esc, Backspace    the menu
  Tab (held)        as fast as possible
  F11, Alt+Enter    fullscreen

Gamepads (any of them; buttons named as on an Xbox pad):

  D-pad, left stick move (up jumps too)
  A, LT             jump
  B, RT             attack
  X, Y              magic
  Start             the equipment screen
  Back              the menu
  RB                fullscreen

The jumps, with the Enhanced gameplay: Yuko leaves the ground as soon as
up (or A, LT) is pressed, and rises and falls under a gravity, as high and
as far as in the game. Let go early for a small jump; the direction held
steers her in the air and turns her round, and the speed she had is kept.
The sword strikes at any time in the air. A jump pressed a little before
landing is made at the landing, and one pressed just after walking off a
ledge is still made; holding up does not jump again. The game no longer
slows down while she is in the air (it does, on the machine, when the screen
scrolls); on the ground it keeps its own pace.

The enemies, with the Enhanced gameplay: striking one as she walks into it,
or what is left of it once killed, no longer throws her up and back; an
enemy only carries her when she comes down onto it from above.

The view, with the Enhanced gameplay: the screen shows more than twice as
much of the way ahead of her (135 dots instead of 64), and more below her
feet (64 dots, 96 as she falls), sliding there as she goes; the scenes that
scroll on their own keep the game's view.

The Classic gameplay keeps the game's own play: its jumps (a crouch first,
then a fixed path), its enemies and its view.

In the equipment screen and the game's other windows: up and down choose,
Space, X, A or RT take, Z, Enter, B or Start go back (and leave).

Opening: Enter, A or Start skip it. Cutscenes: Enter, B or Start skip them.
Visual scenes: Enter, B or Start leave them, Space or A go on at once.

In the menu: the arrows or the D-pad, Enter, Space or A to choose, Esc,
Backspace, B, Start or Back to go back.


Files
-----

  rom/              the disk images the game runs from (never modified)
  fonts/            the bitmap fonts the game's texts are drawn with
  lang/             the languages (lang/README.txt tells how to make one)
  save/             the game's saves, and the settings
  valis2.log        what the last session did (to send along with any
                    problem)
  licenses/         the licences and credits of what the folder holds
