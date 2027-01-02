# Controls (PC)

What the keyboard, mouse and gamepad do in Phantom Hourglass and Spirit Tracks on PC, with the
default settings: Button actions on, Controls set to Auto, Item aiming set to Item-aware, and
the ship and train controls on.

A few things to know first:

- **The mouse is always the stylus.** Left-click and drag on the touch screen whenever a screen
  has no button scheme, or whenever you just prefer it. Charts, notes, fishing, the Ghost Ship
  wheel and the Collection all work this way.
- **Mouse cursor** (Controls, PC and Linux; in the launcher too): Show, or Hide while playing, for a gyro used as a mouse.
  Hidden, it is away on foot, on the ship and the train, in cutscenes and while you aim an item or the cannon, whose own
  mark still shows. With the Boomerang and Bombchus it stays until you start drawing the path. It also stays in menus,
  maps and conversations and wherever you have to point, and always with Input mode Touch, Button actions off or Choices
  with D-pad off. A left click that is not a shot brings it back for 3 seconds.
- **Show / hide mouse cursor** (Gamepad buttons and Keyboard keys, none at first) is a button or key that flips that
  setting while you play. It can be a back paddle: on a Steam Deck, give the paddle a keyboard key in Steam Input and
  bind that key here. Its own button or key given again takes it away.
- **Controls: Auto** turns the controller pointer and the D-pad selectors on only while a
  gamepad is connected. Set Controls to Controller to use them from the keyboard, or Touch to
  turn them off.
- **DS buttons** below means the mapped DS button, so the tables still hold after a remap.
  Vehicle buttons are a separate map and are listed by position.
- Keys are physical positions, so their labels can differ on non-US keyboard layouts.

## Default maps

### Gamepad

The default layout is Xbox. A Nintendo layout and full remapping are under Controls.

| DS button | Xbox layout (default) | Nintendo layout |
|---|---|---|
| A | Bottom face (A) | Right face (A) |
| B | Right face (B) | Bottom face (B) |
| X | Left face (X) | Top face (X) |
| Y | Top face (Y) | Left face (Y) |
| L / R | LB / RB | L / R |
| Start / Select | Menu / View | + / - |
| D-pad | D-pad | D-pad |

Fixed gamepad inputs (the triggers can also be DS buttons, see Remapping):

| Input | Does |
|---|---|
| Left stick | Move, pointer, selectors, cannon crosshair |
| Right stick | Move the pointer (and summon it, see Virtual stylus), aim items, vehicle camera |
| LT / RT | Item actions, vehicle speed steps; LT locks on (see Lock-on) |
| L3 (can be changed) | Swap screens (map peek in Single layout); hold to show or hide the minimap |
| R3 (hold; can be changed) | Blow |
| L3 + R3 (hold) | Shout (whatever buttons the two are; a button of its own can be set, see Remapping; in Phantom Hourglass Link cries out too) |
| Select + Start, or Guide | Program menu. Select and Start follow the DS map on a PC; on a phone they are the controller's own two, and Guide stays Android's |

### Keyboard

| Key | DS button |
|---|---|
| Arrow keys | D-pad |
| X | A |
| Z | B |
| S | X |
| A | Y |
| Q / W | L / R |
| Enter | Start |
| Right Shift or Backspace | Select |
| M (hold) | Blow |
| N (hold) | Shout (in Phantom Hourglass Link cries out too) |
| C | DS lid: tap to close and open, hold to keep it shut. With a controller: Close the DS, on the program menu's Game page, or a button of its own (Remapping) |
| R | Phantom Zelda (Spirit Tracks); Link and Gongoron (Phantom Hourglass) |
| V | The Adventure menu, open and close |
| F | The quick wheel, on foot |
| Recenter mouse (optional) | Puts the mouse pointer back in the middle of the screen, for a gyro used as a mouse: a key or a gamepad button of your own (PC and Linux) |
| Mouse wheel (optional) | Step through owned items on foot (Controls > Mouse wheel picks items: Off, On, Reversed) |

Each item can have a key or mouse button of its own that puts it in Link's hand on foot: Controls > Keyboard keys in
the game, or the Items page of Controller Mapping in the PC launcher. None is set at first.

A WASD preset is offered in the launcher: W/A/S/D move, K is A, J is B, I is X, U is Y, Q is L,
E is R, Enter is Start and Backspace is Select. It does not change the separate ship and train
keys.

## On foot (both games)

| Input | Does |
|---|---|
| Left stick, or the arrow keys | Run. The further the stick, the faster, from a slow walk to a run, in any direction. In Spirit Tracks that needs Left stick set to Analog; else it is eight-way and runs. A gamepad's D-pad is for menus and does not walk (unless the gamepad has no stick) |
| Y held + direction | Walk |
| A | What the action prompt says: talk, look, pick up, throw, climb, or attack in front. Also the next page of dialogue, as B is |
| A + direction | The same when there is something to act on that way; else, or with an enemy near, roll that way |
| A or B, carrying something | A throws it far (at an enemy in the way, in Phantom Hourglass), B drops it at his feet (a pot breaks, as it does with the stylus) |
| A, carrying a Force Gem or the Boss Key (Phantom Hourglass) | Near a free pedestal, or the lock, it goes in, whichever side Link is on. The action prompt says Place there. With two in reach, the one he faces or the stick points at. With the pointer or a finger, tap the pedestal |
| A, carrying a temple's Boss Key (Spirit Tracks) | Near its closed door, Link puts it in the lock, whichever side of it he is on. The action prompt says Place there |
| B | Sword swing (wide slash in Phantom Hourglass) |
| B + direction | The other swing (long slash in Phantom Hourglass) |
| X, or Y + B | Spin attack |
| L or R held | Hold the equipped item ready (see Items) |
| Start (Enter) | The Adventure menu while it is on (see below); else the game's Menu button, and DS Start |
| D-pad Left held a moment (gamepad; Up on the ship or train), V (keyboard), or a click on the Menu button | The Adventure menu, while it is on (see below) |
| D-pad Right held a moment (gamepad), F (keyboard) | The item wheel (see Items) |
| D-pad Left or Right, tapped (gamepad) | The item before or after |
| D-pad Up / D-pad Down (gamepad, on foot) | The Adventure menu's Map / Fast Travel tab |
| Select, or Select + Up | Collection |
| Select + Down | Map |
| Select + Left or Right | The game's other D-pad screens |

A sword stroke or a roll pressed just before the last one is over follows it.

Posts (Phantom Hourglass: the Temple of Ice, Gleeok): push the stick against one for a moment, or press A at it, and
Link hops on. On it, push the stick the way to go for a moment and he hops down there; A hops down the way he faces.

### Item aiming: Targets

**Controls > Item aiming** has four choices: **Item-aware** (the default), **Classic pointer**, **Targets**
(`aim_mode = 2` in `settings.ini`) and **One button** (`aim_mode = 3`, below). With Targets, holding an item ready marks what it can hit: brackets on the one it will
go to, small dots on the others. Use (RT or A) sends it there.

- **Another target:** flick the right stick, or press a direction key, that way.
- **Aim freely:** hold the right stick for 0.2 seconds; let it rest for 0.25 seconds to have the targets back. The mouse and
  a finger aim as they always do.
- **Boomerang:** let go of Use to throw it. Hold Use and flick to add up to five targets in order; **B** takes the last off.
  Of round crystals in a row, one can be left out: take it off with B and flick the same way again. It is passed over, and
  the boomerang flies round it. The line shown is the way it will fly. A crystal a little off the picture is marked at the
  picture's edge, and the picture follows the throw there.
- **Nothing to hold:** with Item ready set to Toggle (Controls, or Accessibility) a press of L or R readies the item and
  another puts it away. A boomerang thrown at its targets puts itself away.
- **What is marked:** enemies, for the bow, the boomerang, bombs, the hammer and the Grappling Hook (Phantom Hourglass), the
  Whip and the Whirlwind (Spirit Tracks); many pots, for the boomerang, bombs, the hammer and the Whip; crystals, for the
  items that light them; torches, for the boomerang to carry their fire; the eyes on the walls and the ghosts of the
  shooting range in Phantom Hourglass, for the bow; and the posts the Grappling Hook pulls Link to. In a boss's room, only what an
  item works on there: in Phantom Hourglass Blaaz's parts, for the boomerang, and the posts at Gleeok, for the Grappling Hook;
  in Spirit Tracks Stagnox, for the Whirlwind, and Fraaz, for the boomerang.
- **Walking enemies:** the item goes to where the enemy will be when it gets there.
- **Aimed as in Item-aware:** the Shovel, the Sand Wand and Bombchus; the rest of a boss, and the other bosses; chests, rocks, Spirit Tracks' eye switches, levers, whip
  posts and whatever else is not marked; and any item when nothing it can hit is on the screen.

### Item aiming: One button

The same marks as Targets, and one button for all of it: L or R, whichever you like (LB or RB; Q or W, or Q or E with
the WASD keys), as you have mapped them. The one pressed first has the item until you let it go; the other does nothing then.
Letting go uses the item, with L too; B puts it away unused.

- **Tap:** the item goes at once to the target marked in front of Link. With nothing marked, straight ahead.
- **Hold:** the item is out and Link stands still. Flick either stick, or press a direction key, for another target. **Let go**
  to use it.
- **Boomerang:** the first mark is number 1. Each flick adds one, up to five; a stick kept out goes on adding that way. With
  nothing that way, a stick kept out draws the path by hand. B and the same flick again leave a crystal out, as in Targets.
- **B** takes a step back: the last mark off, or from aiming by hand back to the marks. With nothing left to take back it puts
  the item away unused.
- **Aim by hand:** keep the stick out for 0.3 seconds, or move the mouse. It stays that way until B.
- **A finger or the stylus** still draws the path or taps the target itself. Letting go then only puts the item away.
- **RT or A** uses the item too, with the button still held: arrow after arrow, or a hammer held for a big blow, or a rope from
  one post to the next. Letting go then only puts the item away.
- **Item ready on Toggle:** nothing is held. A press aims, the next uses.
- **The Whirlwind** turns Link while the button is held and blows as it is let go; blowing yourself (R3, M, the microphone)
  works while it is held.
- **Bombchus:** with Drive it, letting go sends one off and the next press explodes it. With Draw a route, the button keeps
  the map open to draw on, as in the other choices.

### Lock-on

Off by default: Controls > Lock-on, with Button actions on and a gamepad. Hold LT and Link faces the nearest enemy,
marked with corners and an arrow, and walks round it. Let go and press LT again soon for the next one. The sword, what
he throws and the items go at it: with an item out, RT with the aim stick at rest uses it on the enemy (the boomerang
draws its own way there), and the stick aims elsewhere. It lets go with LT, when the enemy is beaten with no other near,
out of sight or far off, and in a conversation, a scene or a new room. With an item already out LT is still that item's
quick action, and an LT set as a DS button stays that button. In Spirit Tracks LT is the Zelda key while she is with
Link, so Lock-on is for the places without her.

Push blocks: in Phantom Hourglass, A on a block holds it, pushing toward it pushes, away pulls, and
sideways or B lets go; levers that are pulled work the same way. In Spirit Tracks, A on a block (or a tap) grabs it; while its arrows are up the left stick or
D-pad pushes or pulls it a square at a time (held, it keeps going; a greyed arrow is a way it cannot go), and B or A
lets go (with a controller or the keyboard, not in Input mode Touch; the touch screen's own arrows still work by touch).
The Tower's two-ringed doors work the same way: A on a ring takes hold of it, and B or A, or the stick held away from the door, lets
go again (a short hint says so). While you steer Zelda to the other ring, B and the stick are hers and Link keeps hold.
With Drawn path, draw her path onto the other ring and she takes it.

Mash A or B wherever the game wants the stylus rubbed to get Link free: frozen, inside a Like Like, or with
something stuck to him (Gels); in Phantom Hourglass also a sandworm and the RUB! sword clashes.

**Auto hourglass** (Phantom Hourglass; Accessibility settings, off by default): in the last fights, Bellum in the temple and on the
Ghost Ship, once the Phantom Sphere is ready, LT (no item held ready) or R on the keyboard taps its icon and the hourglass
is drawn for you; so it is when you tap the icon yourself. The fight goes on while it is drawn (under a second), and a
blow can still break it off. With Lock-on on too, a quick tap of LT draws and LT held locks on. LT does nothing here if you mapped it to a DS button, nor R if you gave it another job.

Phantom Hourglass only: in the Entry Hall of the Temple of the Ocean King, once Link has been past B1, D-pad Up on a
controller or V on the keyboard opens the Adventure menu on the floors he has reached: the one you pick is where 1F's
stairs down lead. The line at the top of the screen says which it is; a press on its right or left half steps to the
next or the one before. With no Adventure menu (switched off) D-pad Up or V goes to the next
floor each time, and from the last back to B1. L and R use the items there as everywhere else.
Free camera (off by default, both games; in Spirit Tracks the USA release only) puts the camera on the right stick on land: all the way round
outdoors, 45 degrees either way in temples and other rooms built for the DS's own view. It needs a controller.
In Spirit Tracks a scene or a conversation shows the game's own view, and the train's camera is not touched.
The Adventure menu (on by default, in Spirit Tracks on the USA release only; Controls > Adventure menu) replaces the game's Menu: Start (Enter), a
click or tap on the Menu button, V, or D-pad Left held a quarter of a second on a gamepad (Up on the ship and the train) opens one menu with Items, Collection,
Map, Sea Chart (Rail Map in Spirit Tracks), Fast Travel and Save tabs, and Select or the Menu bar's Collection opens it on Collection. L and R change tabs, the D-pad or the stick moves, A puts an item in hand or
opens the game's map, chart, Cyclone Slate or save screen, and B, Start, Select, V or the phone's Back closes it.
It opens on Items the first time, then on the tab used last. On foot D-pad Up opens it on Map and D-pad Down on Fast Travel. What opened it does nothing inside until it is let go.
On a potion A drinks it, on land. A D-pad direction that is mapped to another DS button does that instead, and does not open the menu.
In Phantom Hourglass "The game's Collection" on the Collection tab ("Choose a spirit" once there is one) opens the game's
own screen, where the spirits are chosen. At sea the Sea Chart tab also has Salvage and Fish, once Link has the salvage arm
or the rod: the same as those buttons in the game's Menu bar.
In Spirit Tracks "The game's Collection" on the Collection tab opens the game's own screen, for the letters and stamps.

With Button actions off, the buttons are plain DS buttons and movement and combat go back to
the stylus.

### Pointer, choices and shops

Where the touch screen has to be played, a pointer appears: sticks or D-pad move it, A touches
or drags (hold to draw), B taps the back arrow. **Virtual stylus**, under Controls, says when:

- **Fallback** (the default): by itself, and only where the buttons cannot do the job: the title
  and file select, Phantom Hourglass's pause screen, Game Over (with a keyboard alone too: the arrow keys, then
  X), maps and charts, notes and
  puzzles, the Spirit Flute. On foot and in the menu bars the right stick summons it only with
  Button actions off (or a patched ROM, which turns them off) or Choices with D-pad off.
- **Always:** the same, and pushing the right stick summons it anywhere but on the ship or train and
  while aiming an item; B or a short idle dismisses it.
- **Off:** never, but on the two Phantom Hourglass pages with no way back but the pen (below). Other screens without a
  button scheme then need touch or the mouse, but B still taps the back arrow. On Spirit Tracks' Rail Map the D-pad still
  goes from station to station; its flute then blows with R3, M and 1 to 6 only.

The shipyard, the Treasure Teller, and in Spirit Tracks Alfonzo's train cars and Linebeck's trades are played with the pointer
too. B goes back as the page's own arrow or Quit does.

The setting is only about the controller's pointer: a finger and the mouse are always the stylus.

**Input mode**, also under Controls:

- **Auto** (the default) is right for keyboard, controller and touch. On a PC the keys alone play conversation choices,
  shops, the menu bars and Spirit Tracks' held blocks, as a controller does. The pointer comes only with a controller
  connected, and on the Collection's pages (letters, stamps, treasure, spirits) and the shops' below once a direction key is
  pressed: A opens, B goes back. A phone with no controller is played by touch.
- **Controller:** the same, and the pointer is there with no controller connected too.
- **Touch:** no pointer, no item aiming, and no buttons for choices, shops, menu bars, Spirit Tracks' held blocks and Phantom
  Hourglass's fishing: those are touched or clicked. (Phantom Hourglass's blocks and levers, and the Single layout's
  shop page, keep their buttons.)

To skip a scene in either game, press Start: "Skip" comes up at the right edge (top or bottom) for a moment. Press Start again
while it is there (a second press within half a second does not count). In Spirit Tracks' file select, the
questions about erasing a file or copying over one start on "No".

Conversation choices in both games: D-pad or left stick moves the gold ring, A chooses, B chooses the last
answer (mostly "No"). A or B still held or mashed from the text before never chooses: the answers wait until both were let
go for a moment. The same ring marks a shop's wares and the menu bars, in every layout. A turns a message's page; A or B closes
the box of an item Link holds up in Spirit Tracks. Phantom
Hourglass also has a shop selector (D-pad, A to pick, B for Quit; on the Single layout's shop page with no controller too) and a menu and items bar selector (D-pad, A to tap, B to
close the bar). Spirit Tracks has the same shop selector at a shop's counter (the USA release: D-pad, A to pick and
then A to Buy, B for Quit; after a purchase A or B turns the item-get pages) and, on the USA release, the same selector
on its menu bar, on land and on the train, right- or left-handed: it starts on the item in hand, the D-pad moves, A
taps, B closes the bar. On land the right stick brings the pointer there instead, where Virtual stylus lets it. Other releases play their bar with the
pointer or the mouse. The mouse moves the menu bars' highlight too: pointing at a button highlights it, a click taps it,
and a mouse left still does not take the highlight from the D-pad.

The optional action prompt (Accessibility, off by default) only labels what A will do. It changes no controls.

## Items

Hold L or R with an item ready. Item ready (Accessibility) can be set to Toggle if you would rather tap once. The Shooting Range in
Phantom Hourglass, and the Whip Race and the Pirate Hideout in Spirit Tracks, put the item in your hands: there you aim
and use it straight away, without L or R. (In the Whip Race the game puts the whip away on each ledge: hold L or R
there, or tap its button, to take it out again.) Those three fill the window whatever the Screen setting but Both, and
with the mouse you can click a target anywhere in the picture.

- **Use:** RT, A, or left mouse button
- **Quick action:** LT or right mouse button
- **Cancel:** B
- **Aim:** right stick (the left one too while A is held as Use), the mouse position (beside the picture, in the black bars, its nearest edge), or the keyboard's direction keys. The keys aim once the
  mouse has been still for a second and a half, and Link stands while they do; with the mouse in use they walk Link
  (not with Phantom Hourglass's bow out: the game shoots when Link walks, so he stands)

| Item | Control |
|---|---|
| Bow | Aim, hold Use, release to shoot |
| Bombs | Use throws toward the aim, distance from stick push or mouse distance. Quick drops one at Link's feet |
| Boomerang | Hold Use and draw the path, release to throw. LT slows the pen, B walks it back |
| Bombchu | Ready opens its map, the pointer on Link. Hold A or RT and draw the path from him, let go, then A or RT on GO!. The D-pad goes between GO! and CANCEL With **Controls > Bombchu** set to **Drive it** there is no map: RT or A sends it off the way Link faces, the left stick or the direction keys steer it, and RT or A explodes it. It also explodes where it can go no further, or after 100 squares. A finger or the mouse on the item's button still brings the map |
| Grappling Hook, Whip | Move the reticle, tap Use, or hold, move and release to drag. Quick taps just in front of Link |
| Hammer | Reticle, tap Use, or hold to charge |
| Shovel | Reticle, starting just in front of Link; tap Use to dig |
| Whirlwind | Aim, hold Use, release. The blow is supplied for you |
| Sand Rod | Hold Use to paint, move the stick or mouse, release. Quick lifts Link himself |
| Potions | The quick wheel, the Adventure menu, or pointer or mouse |
| Anything else | Pointer or mouse |

### The quick wheel (on foot; Spirit Tracks: the USA release)

A ring of the items and potions Link has, with the game's own pictures. What he does not have yet is not there. The
game waits while it is open. In Spirit Tracks the Spirit Flute is on it too: taking it brings the flute out.

| | Open | Choose | Take | Close |
|---|---|---|---|---|
| Controller | Hold D-pad Right a moment | D-pad, or either stick | A | B |
| Keyboard and mouse | F | Left / Right arrows, or point with the mouse | A's key (X), or click | B's key (Z), F again, or click beside the ring |
| Touch or mouse | Phantom Hourglass: tap the game's Items button (with the Adventure menu off: hold it). Spirit Tracks: hold its Menu button | | Tap a picture | Tap beside the ring, or Back |

Opened with the D-pad it stays up until A or B. Or hold F, choose, and let go to take it; let go with nothing chosen and nothing happens. A
short tap on the Menu button does what it always did.

D-pad Left and Right, tapped, step through the items without the wheel (the "D-pad quick-cycle" setting). On PC,
"Mouse wheel picks items" (Off at first; On or Reversed) lets the mouse wheel step through them the same way on foot,
without affecting open menus or minimap resizing. The left stick and the
arrow keys walk and never open it. With another keyboard layout, A and B are the keys you gave them; if you gave F
another job, F does that and does not open the wheel.

A potion is drunk by the game itself, so each kind heals what it always did. If Link's hearts are already full, the
game's "Drink the potion?" is left for you to answer.

### Saving from the Adventure menu

Save asks "Save your adventure?" (A or a tap on Save; B or Cancel to go back), then the game saves with its own save
screen, which is answered for you. "Saved!" shows once it is done.

Quit, under it, asks "Quit the game?" and leaves as Quit in the main menu does: Continue brings you back to that
moment. The question starts on Cancel.

### Fast travel (Spirit Tracks: the USA release)

The Adventure menu's Fast Travel tab takes you to the places you have already opened in the game. Pick one with the
D-pad, the stick or a tap, and press A (or tap it again). The others show as ???.

- Phantom Hourglass, while sailing: the Golden Frogs you have hit with the cannon, once you have the Cyclone Slate and
  that sea's chart. The game opens the Slate and draws the frog's symbol for you.
- Spirit Tracks, while driving the train: the Warp Gates you have opened with the whistle. You can go to any of them
  from anywhere on the rails but a tunnel, not only to the gate's partner. The picture fades to white and you come out
  of the gate.

It is the game's own warp, and your buttons, keys and touches wait until you arrive. If the train's Menu bar is open
when you choose a gate, it closes first.

The tab shows what fits the place you are in. In the Temple of the Ocean King it shows the temple's floors, chosen in
the Entry Hall. In the Tower of Spirits it shows the doors of the stairwell you have reached (Floors 1, 4, 8, 13 and
18), and takes Link to the one you pick, from the stairwell or the Tower's entrance. A floor whose
sea chart or rail map Link has says which one. Anywhere else on foot it shows the
ship's or the train's places in grey, with a line that says where you can use them.

## Phantom Hourglass: Gongoron

In the Goron Temple and against Dongorongo, with **Gongoron on buttons** switched on (off by default). Everywhere
else, and with it off, these buttons do what they always do.

| Action | Gamepad | Keyboard |
|---|---|---|
| Swap Link and Gongoron | Tap LT | R |
| Walk or roll the one you have | Left stick | Move keys |
| Gongoron: roll at the nearest enemy that way, and jump at them | B | The B key |

With no enemy in reach B rolls him straight on, for as long as it is held; pressing it in a roll does not stop the roll.
Dongorongo is hurt only from the side: his head bounces Gongoron off. While Gongoron rolls the right stick rests. A tap
on his portrait still swaps.

LT does this only if it is not mapped to a DS button, and R only if it is not mapped to something else. The
swap works while the game shows its own portrait for it: not before Gongoron has joined, and not once the bridge is down
in the boss fight, where Link goes on alone. There LT is still Lock-on's and the item's.
With Lock-on on as well, a tap of LT swaps and holding it locks Link on; Gongoron himself does not lock on.

## Phantom Hourglass: the ship

With Free sailing on (Game menu), the ship goes where you point the left stick. Go sets off without
drawing a route: the chart comes up for a moment, then the ship is yours. Let go of the stick and it holds its course.
The view comes round behind it. Land, rocks, enemies, cyclones and harbours work as they always have, and the ship
sails on by itself into the next sea.

Hold Stop to back up: the ship stops first, then goes slowly backwards, and the left stick swings the stern to its
side. It stops before land, rocks, a harbour or the edge of the sea. Let go and it stops; Go sails on ahead.

On the chart, click a harbour's anchor, or go between them with D-pad Left and Right and press A, and the ship sails
there by itself, round land and rocks. Push the stick to take over. You can still draw your own route from the ship.

The game's own Hand Setting (Options on its file screen) may be right- or left-handed: the lever moves to that side.

On a phone with a wide picture, the on-screen A B X Y, Start and Select step aside at sea where they would cover the
Go / Stop lever, Route or Menu.

While you sail freely, Linebeck keeps his routine calls to himself ("And we're off!", "Hard turn to port!", "OK, end of
the line!"). The story, "Enemy sighted!", "Hazard ahead!" and what he shouts when the ship is hit are always there.
Linebeck's sailing calls (Game menu) brings the others back; without Free sailing they are always on.

With Free sailing off, or on other releases, the ship only follows the route you draw on the sea chart, but for
[the way to the Ghost Ship](#steering-to-the-ghost-ship), where you steer it by its wheel either way.

| Action | Gamepad | Keyboard and mouse |
|---|---|---|
| Go | RT | Up |
| Stop | LT | Down |
| Back up (free sailing) | Hold LT, left stick to steer | Hold Down, Left and Right to steer |
| Jump | Left face button | Space |
| Fire the cannon | Bottom face button (A), at the crosshair; hold to keep firing | F, or left-click the sea; hold to keep firing |
| Steer (free sailing) | Left stick | Left and Right |
| Move the crosshair | Left stick; right stick with free sailing | Move the mouse |
| Sea chart | Top face button (Y) | R, or click Route |
| Camera | Right stick (free sailing: push the crosshair past the screen's edge) | W, A, S, D, or hold the right mouse button and move |

In the fight with the Ghost Ship the ship steers itself, but the crosshair, the cannon and the camera work the same.
The Cannon Game (Salvatore's targets) has the same crosshair, Fire and Jump. Nothing is steered there, so either stick
moves the crosshair, whatever the Free sailing setting, and so do the arrow keys.

The crosshair appears once the ship has its cannon. A shot with it never presses the lever, Jump, Menu or Route: over
one of them, or right beside the ship, it goes to the nearest place the game takes. The crosshair
follows the mouse over them too, and a click there still works the lever, Jump, Menu and Route as the stylus does; a
click anywhere else fires. On releases other than USA and Europe the mouse and the pointer stay the stylus at sea, and Fire shoots
at the pointer, or straight ahead without one.

On the chart, and on land and dungeon maps, hold A with the pointer or drag the mouse to draw.

Three pages of Phantom Hourglass are drawn on in the middle of a scene, and the pointer comes up on them by itself: the
number sign by Oshus's sword door, the doors opened by a symbol drawn "in a single stroke", and the slip the postman
has you sign. Hold A and move the stick or the D-pad to draw, let go to lift the pen; a door judges the drawing as soon
as you let go. The A that opened the page draws nothing: let it go first. On the slip, OK and Rewrite are pressed with
the same pointer; on the sign, B goes back. The slip and the doors have no way back, so there the pointer comes up even
with Virtual stylus Off (USA release).

The first sea chart, whose corner Oshus asks you to rub before you sail to the Isle of Ember, is rubbed with the pointer,
which comes up there by itself, whatever Virtual stylus says: move it with the stick, the D-pad or the arrow keys and hold
A to rub. A finger or the mouse rubs it directly.

The map by Astrid's door, in her basement on the Isle of Ember, wants the island's three torches marked. Walk up to it,
press A and read its text; the pointer comes up there in the same way, and A marks a place. The game takes no marks before
Kayo has told you the secret.

**Auto Puzzle Solve** (Accessibility settings, off by default) is one setting for both. On, they are done for you when you play with
a controller or the keyboard: read Oshus's text, and a moment later the island appears; at Astrid's map the text is left up
to be read (A turns the page sooner), the three marks are made and the door opens. It can be changed in the middle of a
puzzle. A finger or the mouse does them by hand either way.

In the battles with Bellum a Phantom Sphere stops time when an hourglass is drawn over the battle. While one is ready
the right stick brings the pointer up on the sphere's icon (not with Virtual stylus Off, or while the free camera has the right stick): A opens
the drawing, then draw as above. With Auto hourglass on it stays away, unless that gave up. The pointer goes away once time stops, or with B.

A picture on a wall (Phantom Hourglass: the numbered map in the Temple of Fire, the smith's Triforce, the sun crest's
tablet) and the Cyclone Slate fill the touch screen: B goes back to play, and the map button (Select + Down, or L3 or
Tab in the Single layout) does what their green Map or Sea Chart button does. There the map button, or B, goes back to
the picture or the slate. This works with every Controls and Virtual stylus setting. If a screen does not close,
log.txt has a line starting "screen:" for each B or map press there, saying what it was taken for.

The salvage arm: the left stick, the D-pad or Left and Right move it along, and it stays where you leave it. The right
stick, the left one's up and down, or Up and Down set its speed (up slower, down faster), as do LT (slower) and RT (faster), going down and coming back up with a treasure alike. B is the Back button, and
the mouse can drag the lever. The arm's view under water fills the window. The five on buttons and keys (left, right, slower, faster,
back) can be the arm's own: Remapping.

### Fishing

| Action | Gamepad | Keyboard | Mouse |
|---|---|---|---|
| Set the hook, answer "PULL!", ease the line | Left stick down | Down | Drag down |
| Reel in | Hold A | Hold A's key | Draw circles |
| "LET GO!" | Let go of both | Let go of both | Let go |
| Leave | B | B's key | The back arrow |

The quick wheel, the D-pad quick-cycle and the Adventure menu stay closed while Link fishes, and in the other mini-games
where the game has no Menu button up: the Cannon Game, salvage and the Shooting Range, and in Spirit Tracks the Goron
Target Range, the Whip Race and the Pirate Hideout.

**Fishing assist** (Accessibility settings, off by default): set the hook, then only hold A. It reels, eases the line before it
breaks and lets go when told. The sea and the deck are one picture that fills the window or the phone's screen, whatever the Screen setting but Both.

### Steering to the Ghost Ship

In the fog before the Ghost Ship, and nowhere else, the ship has a wheel to steer it by, Free sailing on or off:

| Action | Gamepad | Keyboard | Mouse |
|---|---|---|---|
| Turn the wheel | Left stick; farther turns harder | Left or Right | Hold the button to one side of the wheel; farther out turns harder |
| Straighten up | Let go | Let go | Let go |
| Go, Stop | RT, LT | Up, Down | Click the lever |

## Spirit Tracks: the train

| Action | Gamepad | Keyboard and mouse |
|---|---|---|
| Speed up | RT, one notch a press | Up |
| Slow down, reverse | LT, one notch a press | Down |
| Switch the track | D-pad Left or Right | Left or Right |
| Whistle | Left face button; hold to keep it sounding | Space; hold to keep it sounding |
| Fire the cannon | Bottom face button (A), at the crosshair; hold to keep firing | F, or left-click the view; hold to keep firing |
| Move the crosshair | Left stick | Move the mouse |
| Camera | Right stick | W, A, S, D, or hold the right mouse button and move |
| Boost (with Button actions on) | Hold L or R, both for more | Hold Q or E, both for more |
| Route map | Top face button (Y) | R, or click Route |

**Train speed** (Settings, Game; Normal by default) makes the train 1.5 or 2 times as fast, forward and in reverse, with nothing
held, and its brakes stronger, so that it stops in the same distance. 1st gear goes only as fast as the speed limit signs allow with a passenger on board. The
boost is the same at every setting and always faster, and its button stands beside the lever while the train moves (Ship and train hints). It needs Button actions;
Train speed does not. Stages with their own speeds, as the Dark Realm, keep them.

Catching a rabbit: either stick or the arrow keys move the crosshair, and the Fire button (the bottom face button), X or F throws the net; with
the mouse, click where it should land. The train's other controls do nothing until the rabbit is caught or gone.

The mouse still works the lever, the whistle's cord, the rail switch, Menu and Route as the stylus does: a press that
starts on one of them drags it, anywhere else it fires. The crosshair follows the mouse everywhere, over them too.

**Cannon aim assist** (Settings, Controls; off by default) helps the stick's crosshair on the train and, in the USA
release of Phantom Hourglass, at sea: it slows over an enemy, settles on it once the stick is let go, turns orange and
goes along with it, and the shot goes to the enemy. The mouse and touch are never helped.

Braking stops at Stop before Reverse (press again after a short pause), and on the USA release
a track switch can be chosen before the fork; pressing the same direction again cancels it.
Both behaviours have settings. Other releases keep their own gear count and switch right away.

The first ride, with Alfonzo, has no Route button yet, so the rail map does not open there. The switch answers once he has
finished talking.

On the Rail Map (USA release) the D-pad goes from station to station and A draws the route there along the open rails;
then Left and Right choose GO! or CANCEL, A answers, and B cancels. The edges of the map, where the rails go on into the
next realm, are stops too. Only stations the map already shows are offered. The left stick still moves the pointer
freely, to draw by hand with A held. With no controller the arrow keys do the same. By finger or mouse, tap or click a
station and its route is drawn; drawing by hand works as always.

The rail map and the Collection with its pages (stamp book, letters, treasure, train parts), opened from the train, are
left with B, a page at a time.

### Spirit Flute

To take the flute out, on foot: "Spirit Flute" at the head of the Adventure menu's Collection tab (Select opens it
there), or the flute on the quick wheel. Nothing is played, so this is the way at a song stone or with a Lokomo. A song in
the list under it takes the flute out and plays that song. On the train there is no flute, as in the game.

A song stone sings over and over once Link looks at it. While it does, the Adventure menu, the quick wheel and (with the
Adventure menu off) Start for the game's own Menu bar all work, to take the flute out; B steps back from the stone.

| Input | Does |
|---|---|
| Left or Right, or left stick | Slide between pipes (pointer assist on); let go and the flute stays there for a moment, to blow that pipe or to slide on |
| L, R, X, or R3 | Blow the current pipe: a tap plays its whole note, held it plays on |
| 1 to 6 | That exact pipe, selected and blown: a tap plays its whole note, held it plays on |
| M | Blow |
| Menu, Game, Play a song | Pick a song with Left and Right, A plays it, while the flute is out |

**Flute buttons** is a setting (Accessibility, USA release only), off by default. When on, each pipe has its own button, shown on the pipes (no sliding or blowing needed):

| Pipe | 0 (green) | 1 (white) | 2 (teal) | 3 (orange) | 4 (yellow) | 5 (purple) |
|---|---|---|---|---|---|---|
| Controller | D-pad Left | D-pad Up | D-pad Right | Left face (Y / X / Square) | Top face (X / Y / Triangle) | Right face (A / B / Circle) |
| Keyboard | 1 | 2 | 3 | 4 | 5 | 6 |

Bottom face (B / A / Cross) always steps back from the flute. The left stick still slides, L and R still blow, and touch/mouse still work. On a phone the pictures on the pipes are buttons too: a finger on one plays that pipe, anywhere else on the flute works as before. They are the numbers 1 to 6, or a connected controller's own buttons.

Auto Duet is a setting (Accessibility), off by default. With no gamepad and Controls on Auto, 1 to 6, M and
the mouse are the flute controls.

Auto Blow is a setting (Accessibility), on by default: while a finger or the mouse holds the pipes, Link blows
by himself once the pipe under his mouth has stayed put a moment, so the pipes only need sliding.
The pipe under his mouth when you first touch waits a little longer (about 0.3 s), so you can
grab the pipes and slide to your first note without sounding the one at rest.
Lift to stop the note. In a Lokomo duet each pipe you land on plays one short note, so slide
or tap from note to note; for the same note twice, lift between. Auto Blow stays out of Auto
Duet's way.

### Phantom Zelda

USA release only; other releases keep the DS stylus controls, so draw with the mouse. The
Zelda key is R on the keyboard and LT on a gamepad while she is with you and no
item is held ready (D-pad Up if LT is mapped to a DS button, or the gamepad has no stick).

- **Drawn path (default):** hold the Zelda key and steer with the stick or arrows to draw her
  path, release and she walks it. A quick tap turns the view to her or back.
- **Free move:** a tap hands movement to Zelda or back to Link. While you have Zelda, A uses the thing the label names:
  Warp (an eye), Light (a torch), Hit (a crystal switch), Talk (another Phantom), Grab (a ring of a two-ringed door),
  Lift and Place (the Tower's big key and its door).
- **Direct:** every order has a button, key or mouse action, and nothing needs the stylus. A tap swaps Link
  and Zelda; the one you are not steering stands still.
- **Call and stay are the same in all three**, while you have Link: hold LT and press D-pad Down, or press G, to call her;
  hold LT and press D-pad Up, or press Shift + G, to have her stay where she is. Holding the Zelda key alone never calls.
  On a phone without a controller, tap the game's Call picture. If D-pad Up is the Zelda key, or D-pad Down has another
  job, holding the Zelda key calls her while Call shows; where D-pad Up is the Zelda key or has another job, there is no
  button for stay. A small hint by her picture names the buttons for a moment: for call while the game shows Call, for stay
  while she follows Link.
- Riding her shield, a direction plus A hops off that way (in Direct, the stick is hers as soon as Link is aboard).

In Hyrule Castle, where Zelda walks as herself, all three work the same way: she walks, follows a path, comes and stays. She
has no sword, no shield and nothing to use there.

A path drawn with the stick or the keys can go past the edge of the picture, as with the stylus: the view follows it, goes with
her as she walks it, and comes back to Link when he moves. It goes up and down stairs too.

Direct, while Zelda is in a Phantom:

| Action | Gamepad | Keyboard and mouse |
|---|---|---|
| Swap Link and Zelda | Tap LT | R |
| Walk the one you have | Left stick | Move keys |
| Zelda: attack, light a torch, strike a switch, roll (hold) | B | The B key |
| Zelda: raise the shield | Hold LT | Hold Left Shift |
| Zelda: lift the Tower's big key, then put it in its door (close by, when the label shows) | A | The A key, or right-click it |
| Warp Phantom: pick an eye and go | Y, right stick, A | Right-click the eye |
| Link: call her | Hold LT, D-pad Down | G |
| Link: tell her to stay | Hold LT, D-pad Up | Shift + G |
| Link: send her ahead | Hold LT, D-pad Right | Right-click the spot |
| Draw her a path | Hold LT, left stick | Right-drag |

On a phone without a controller, the ZELDA button on the screen is LT: tap it to swap, hold it for Zelda's shield, or,
as Link, hold it and steer the D-pad to draw her a path. The DS's own icons stay on the screen for touch.

Left Shift and G do this only if they are not mapped to something else. While an item is held ready Direct rests, G too. The stick goes back to Link by himself when
he is hurt, in a cutscene, in another room, or when she leaves the Phantom. In the Single layout the DS's view and
Call icons are left out, and a small badge names who has the stick for a moment after each change.

## Program hotkeys

Fixed keys, both games, while the program menu is closed:

| Key | Does |
|---|---|
| Esc or F1 | Program menu. Over the Adventure menu, the quick wheel or the Save question, Esc goes back instead, as B does; F1 still opens the program menu |
| F11 or Alt + Enter | Fullscreen |
| Tab | Swap screens (map peek in Single layout) |
| F2 | Both screens stacked, or bottom |
| F3 | Sharp pixels or smooth |
| F4 | FPS counter |
| F6 | Minimap on or off |
| F5 / F8 | Save state / load state, selected slot |
| F7 / Shift + F7 | Next / previous slot |
| F9 | Continue from the resume state, at once (Continue in the program menu asks first) |
| F12 | Screenshot of both screens |
| ` held | Fast-forward, as fast as the machine runs it |
| F10 | Developer pause, only with developer tools on |

In the program menu: arrows move and step values, Enter or Space chooses, Esc goes back, F1
closes from anywhere, PageUp and PageDown change tab, Home and End jump to the ends. On Save
States, S saves and L loads (L asks first; F8, while you play, does not). On Trophies, S cycles the filter and Delete opens Icons and
reset. The mouse hovers, clicks and scrolls there too. On a gamepad the menu follows your map:
A chooses, B goes back, Start closes, L and R change tab, X and Y save and load a state
(Y asks first).

**Volume** (Audio in the program menu and in the launchers, both games): Master, Music, Sound effects and Low health beep, 0 to 100 %
in steps of 10, all 100 by default. Left and Right move a slider, or drag it with the mouse or a finger; the menu's sliders are heard
while they move. On PC, Mute in the background (off by default) silences the game while another program has the keyboard.

The minimap can be dragged, resized by its corner or the wheel, and clicked to swap screens.

The hints on the screen (Map and Hide beside the Single minimap, Button names in text, the title's Start) name the
controller's buttons only while a controller is what you last used, and the keyboard's keys after a key or a mouse
click. They, the menu's bottom line on PC and phone, and the texts follow the player's own buttons. In Single, Minimap hints (Accessibility, on PC
and phone) turns off the Map and Hide buttons; their keys, L3 and the minimap itself still work.

**The temple's timer** (Phantom Hourglass, Single and Touch): in the Temple of the Ocean King the hourglass and its time are shown at the
top centre of the picture instead of on the small minimap. On the temple's floors the minimap is small and see-through, solid
while a Phantom is near, and see-through again where it would cover one (a size and place of your own are kept).

**Achievement pop-ups** (Display, Phantom Hourglass, on by default)
turns the banner at an unlocked achievement off; it is unlocked all the same.

**Ship and train hints** (Accessibility, both games, on by default): your own buttons or keys beside the game's controls on the
ship (Go, Stop, Menu, Jump, Route) and on the train (the lever, the whistle, Route, Menu, and the rail switch while it is
up, and the boost while the train moves), as you have mapped them. Not when you play by touch alone, and never over the minimap or the crosshair. Off or on
at once in the game's menu; also in the launcher's settings, on PC and phone.

## The launcher

In the Phantom Tracks suite launcher: arrows or the left stick move, Enter or Space confirms,
Esc goes back, Tab switches game, D is the game page, O launcher options, S settings, M music,
C change ROM, R continue, U update, B (or a press on the right stick) Boss Rush, Q quit. Settings and About scroll with the wheel or
PageUp and PageDown. Tab and the letters work on Home, a game's page and launcher options (R and U on Home, C not on the
options). Any key or button skips the intro. Dropping a ROM file on the window
installs it.

Launcher options > Background puts a PNG or JPG of your own behind a game, each game its own. The launcher keeps a copy, so the
original can be moved. The game's own removes it.

Gamepad navigation in the launcher is fixed by position and does not follow the DS map: the
bottom face button or Start confirms, the right face button goes back, the left one is the game page, the top one music,
and Select the launcher options. LB or RB switches game; in Settings and About they scroll, and in Controller mapping
they (or PageUp and PageDown) go between On foot, Train, Boat and Salvage.

The standalone single-game launchers (Phantom Hourglass's has a mapping page for the buttons on foot) have the arrows, Enter, Esc, PageUp and PageDown and the
mouse, without the suite letter shortcuts.

## Remapping

- **On foot:** the 12 DS buttons, on the gamepad and the keyboard, plus the blow, lid and
  Zelda keys. On PC, the middle mouse button and both side buttons (Middle mouse, Mouse 4, Mouse 5) can be bound
  wherever a keyboard key is accepted, including the train, ship and salvage actions (in game and in the suite
  launcher); left and right clicks remain reserved. On the PC Keyboard keys page, each game's field items (no potions;
  USA release only in Spirit Tracks) also have a binding row (none at first) to put that item straight in Link's hand
  on foot. In game under Controls, or in the suite launcher's Controller mapping. Guide stays
  reserved, and moving the sticks is not DS-bindable. LT and RT can be DS buttons on a PC, not on a phone;
  one that is no longer uses or cancels an item, and stays the lever on the ship and the train.
- **Swap screens and Blow:** L3 and R3 at first, on the same pages, PC and phone. Any button but Guide, LT and RT;
  L3 and R3 can then be DS buttons. Shout is the two together, wherever they are. On the keyboard Blow has its key there
  (M) and the swap stays Tab.
- **Save state, Load state, Close the lid, Shout:** a controller button of their own on the same pages, on a PC; none at
  first. A back paddle is a good place. Save state saves to the slot chosen on Save States, as F5. Load state must be held for half a
  second, so a stray press loses nothing. The lid: a tap closes and opens it, held it stays closed. Not A, B, Start, the
  D-pad, LT or RT; press the button it has once more to take it away.
- **Train and Boat:** their actions (seven for each; Go, Stop and the lever are always on the
  triggers too), gamepad and keyboard in the suite launcher's Controller mapping, the gamepad's on the phone under
  Controls, Gamepad buttons. Sticks, triggers and the mouse camera stay fixed. While you are
  driving, a vehicle button wins over the on-foot map. The cannon's Fire is one of them: it can go on a face
  button, LB, RB or the D-pad, or on any key. It fires in the Cannon Game and throws the rabbit net too.
- **Salvage arm (Phantom Hourglass):** move left, move right, faster, slower and back to the ship, on the launcher's Salvage page
  (gamepad and keyboard) and on the phone under Controls, Gamepad buttons. They are the on-foot map's Left, Right, Down, Up and B
  until you give one a button or key of its own; then all five are the arm's own while it is down. The sticks, LT and RT and
  the mouse always work it.
- Binding something already in use swaps the two, so nothing is lost. Reset rows put the
  on-foot map with Swap screens and Blow, the keyboard, or one vehicle set back to default. Reset all buttons and keys, in game, puts the
  on-foot map, the keyboard and that game's vehicle back.
- Everything else on this page is fixed. Take care binding a DS button onto a hotkey like F5
  or Tab: both can fire.
