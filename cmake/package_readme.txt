Valis II X68000 Recomp @V2_VERSION@
================================

Mugen Senshi Valis II (Telenet, 1989), the Sharp X68000 version, recompiled
to run natively on Windows.

This folder was made from its owner's own disk images: it holds the game's
data and code translated from it, for that owner's use only. Do not pass it
on.


Starting
--------

Run valis2.exe. It opens on its menu, under the game's artwork, while the
music of the game's title screen plays once (it stops when a game starts):

  New game         a game of its own settings and cheats (below)
  Continue          one of the games made before (none yet: greyed)
  Music mode        the game's own music mode
  Settings          the volume, the display and the controls, for every game
  Quit

New game: each game keeps its own settings, its own cheats and its own saves.
A new game has no save yet: "Load Game", in the game's own window, finds only
the saves this game made after its acts (the save a dumped disk may carry is
left out).

  Gameplay          Enhanced (Yuko's jumps, the enemies, the view, the pace:
                    see below) or Classic (the game's own play); it may change
                    during the game
  Language          the language of the texts and of the subtitles of the
                    opening and the ending (English; Japanese: the original
                    texts, no subtitles; another one when its folder is in
                    lang/); it stays the game's
  Opening           played, or skipped
  Savestates        No, or Yes: five savestates for this game (below)
  Cheats            No, or Yes: the game's own developer functions, chosen
                    here, and a page of them in the menu during the game
    Start at act    the game starts at one of its six acts
    Full equipment  every weapon, suit and magic at the start
  Launch the game

The page starts from the choices of the last new game (the cheats always at
No; the savestates at No the very first time). A game made before version
0.44.0 has no savestates.

Continue shows a picture of each game as it was left, the one left last
first, six a page, with where it was left (act and scene), its language and
its cheats; below, its settings, how long it was played and when, and how
many savestates it holds when it has them. Enter or A
takes the game up again exactly where it was left: the very moment of its
picture, the last moment of the action before it was left (left during a
cutscene, a visual scene, the equipment screen or a window of the game, it
goes on from the end of the action before them: they are seen again). A game
never in the action starts again from its beginning. Del or Y deletes a game,
after a question.

During a game, Esc or Backspace (Back on a gamepad) opens the menu over it,
the game waiting behind: go on, read the tutorial, use its savestates (when
it has them), change its gameplay, the volume or the display, use its cheats
(when it has them: refill the health, end the scene), return to the main
menu or quit; the game is kept in either case, as when the window is closed.
The game also waits while its window is not in front.

Savestates (a game made with them): five slots, each the game at a moment of
the action with its picture. "Savestates" in the menu, then Save or Load,
shows the five pictures; during the game, LB or L shows them at once to load
one, RB or S to save (and switches between the two). Enter or A saves in the
slot chosen (a used one after a question; the game goes on) or loads it (no
question: the game goes on from there); Del or Y empties a slot after a
question; Esc or B goes back. A savestate is made during the action only (not
in the opening, a cutscene, a visual scene or a window of the game). The
saves the game makes itself after its acts are not part of a savestate. The
savestates are kept in the game's folder and go with it when it is deleted.

The tutorial tells what the status bar, the jewels, the magics, the weapons,
the suits and the items are for, with the game's own pictures
(lang/<language>/tutorial.txt, English when the language has none); a weapon,
a magic or a suit not found yet in the game is shown as ???. In it: left and right turn
the pages, up and down choose a subject or scroll, Enter or A reads the
subject chosen, Esc or B goes back.

  Volume            0 to 100 %
  Display           window or fullscreen (also F11, or Alt+Enter)
  Controls          the keys and buttons of Yuko's actions (below)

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
  L, S              the savestates: load one, save (a game made with them)
  Tab (held)        as fast as possible
  F11, Alt+Enter    fullscreen

Gamepads (any of them; buttons named as on an Xbox pad):

  D-pad, left stick move (up jumps too)
  A, LT             jump
  B, RT             attack
  X, Y              magic
  Start             the equipment screen
  Back              the menu
  LB, RB            the savestates: load one, save (a game made with them)

These are the defaults. Settings > Controls (from the start menu, or from the
menu during a game) gives Yuko's seven actions (jump, down, left, right,
attack, magic, the equipment screen) other keys and buttons, two keys and two
buttons each, for every game. The arrows choose a cell; Enter or A, then the
key or the button to give it (Esc or Back: no change); Del or Y empties it;
"Reset to defaults" brings the keys and buttons above back. A key or button
given to an action leaves the one that had it. Esc, Back and the D-pad cannot
be given; the D-pad and the left stick always move Yuko, and the keypad's 1,
3, 7, 9 keep their diagonals unless an action takes them. Backspace, Tab,
F11, L, S, LB or RB given to an action no longer does what is listed above
(Esc always opens the menu, Alt+Enter always switches to fullscreen). The
windows of the game (the equipment screen, the new game, the save, the music
mode) follow the keys chosen: the attack's choose, those of magic and of the
equipment screen go back; on a gamepad they keep their buttons (A or RT
choose; B, X, Y or Start go back), as do the opening, the cutscenes and the
visual scenes, with Enter and Space on the keyboard.

The jumps, with the Enhanced gameplay: Yuko leaves the ground as soon as
up (or A, LT) is pressed, and rises and falls under a gravity, as high and
as far as in the game (higher and further once the game's own jumps are,
from an item of act 2 on). Let go early for a small jump; the direction held
steers her in the air and turns her round, and the speed she had is kept.
The sword strikes at any time in the air. A jump pressed a little before
landing is made at the landing, and one pressed just after walking off a
ledge is still made; holding up does not jump again. The game no longer
slows down while she is in the air (it does, on the machine, when the screen
scrolls); on the ground it keeps its own pace.

The enemies, with the Enhanced gameplay: striking one as she walks into it,
or what is left of it once killed, no longer throws her up and back; an
enemy only carries her when she comes down onto it from above.

The flying enemies, with the Enhanced gameplay: they glide instead of leaping
a few frames apart, and turn round instead of turning square; along a
diagonal they go no faster than along an axis. Those that chase Yuko go
slower than she walks and turn by degrees, and the swoopers of act 6 all fly
at one speed. They follow the same paths and shoot as in the game; the
bosses are left as they are.

How the enemies come into sight, with the Enhanced gameplay: they are made
out of sight, then come in from the edge of the screen instead of showing up
half seen at its top; the flyers slow down as they come in (a third of their
speed at first, theirs again in about twenty frames) and the darts of act 6
come in at 4 dots a frame for about twenty frames before their 16; one that
leaves the screen by a little comes back as it went instead of being made
again at its place; one that shows up in the middle of the screen fades in
over twelve frames of the action. The bosses are left as they are.

The pace, with the Enhanced gameplay: the bosses are fought at full pace (on
the machine the game slows down as a boss, its parts and its shots fill the
screen, down to half its pace or less), so faster than on the machine; and a
hit no longer stops the action while the health gauge is drawn again (up to
seven frames in act 6).

The view, with the Enhanced gameplay: the screen shows more than twice as
much of the way ahead of her (135 dots instead of 64), and more below her
feet (64 dots, 96 as she falls), sliding there as she goes; the scenes that
scroll on their own keep the game's view.

The Classic gameplay keeps the game's own play: its jumps (a crouch first,
then a fixed path), its enemies, their flight, how they come, its view and
its slowdowns.

In the equipment screen and the game's other windows: up and down choose,
Space, X, A or RT take, Z, Enter, B or Start go back (and leave).

In the music mode: up and down go to the next and the previous song (held,
the songs follow after a moment, about seven a second); Enter or Space, A,
B, X, Y, RT or Start play it; the menu (Esc, Backspace, Back) leaves it.

Opening: Enter, A or Start skip it. Cutscenes: Enter, B or Start skip them.
Visual scenes: Enter, B or Start leave them, Space or A go on at once.

In the menu: the arrows or the D-pad, Enter, Space or A to choose, Esc,
Backspace, B, Start or Back to go back; Del or Y deletes a game in Continue,
or a savestate.


Files
-----

  rom/              the disk images the game runs from (never modified)
  fonts/            the bitmap fonts the game's texts are drawn with
  lang/             the languages (lang/README.txt tells how to make one)
  artwork/          the picture of the start menu (title.png; without it,
                    the menu shows the game's name)
  save/             the settings (settings.dat) and the games (games/, a
                    folder each: its settings, its saves, the state it was
                    left in, its picture, its savestates)
  valis2.log        what the last session did (to send along with any
                    problem)
  licenses/         the licences and credits of what the folder holds
