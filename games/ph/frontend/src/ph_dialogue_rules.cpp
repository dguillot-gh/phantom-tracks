// The rules for Phantom Hourglass's text that names the player's controls (ph_dialogue.hpp; format: engine
// bmg_text.hpp). Each rule names a page of the game's messages by file, message and page and holds the CRC-32 of that
// page in the English text of the USA release, and our replacement lines, written for Button actions
// (ph_actions.hpp): {A} talks, lifts, opens and attacks in front of Link, {B} slashes, {X} spins, {A} with a way rolls.
// Each token is the key or controller button the player bound to that DS button; {MOVE} is how Link walks (the keys
// bound to the D-pad, the left stick). The first block is the keyboard's (the mouse is still the stylus), the --pad
// block a controller's (and the phone's on-screen buttons, when there is no --phone block).
//
// The pages (file, message, page, CRC) and the line layout follow LinkFarore's PH-PC-Recomp (runtime/data/dialogue.txt,
// commit 4797c2a); its wording is kept where it suits this program's controls and changed where they differ. No game
// text is here: a page whose CRC does not match is shown as the game has it.
#include "ph_dialogue.hpp"

namespace ph::dialogue {

const char* const kRules = R"RULES(
# ---- first steps (Mercay Island) ----
@ demo 49 0-1 86c623f2
Oh...can you walk?

{c2}Use {MOVE}{c0} to walk,
or {c2}click{c0} where you want
to go with the {c1}mouse{c0}.
--pad
Oh...can you walk?

Walk with {c2}{MOVE}{c0}.
--phone
Oh...can you walk?

Walk with {c2}{MOVE}{c0},
or {c2}touch{c0} where you want
to go.

@ main_isl 4 0 b5c76928
Ho, there, friend!
Click on me, or walk up
and press {c2}{A}{c0}!
--pad
Ho, there, friend!
Walk up to me and
press {c2}{A}{c0}!

@ main_isl 6 0 33969df2
Yep! That's how it's done!
{c2}Click{c0} on people, or press
{c2}{A}{c0} by them, to speak.
--pad
Yep! That's how it's done!
Just press {c2}{A}{c0} near people
to speak with them.

@ main_isl 7 2-3 4308c2c6
Would you mind moving
them? Walk up to a rock
and press {c2}{A}{c0} to lift it.
Then press {c2}{A}{c0} again to
throw it.{0aff0200014a3000}

@ main_isl 8 0 e831f564
Press {A} by other things
too, like signs and barrels!

@ main_isl 0 0 746356ee
You got{c1} Oshus's sword{c0}!
Click an enemy to attack,
or press {c2}{B}{c0} to slash.
--pad
You got{c1} Oshus's sword{c0}!
Press {c2}{A}{c0} near an enemy
to attack, or {c2}{B}{c0} to slash.

@ main_isl 45 1-2 e672d357
Press {c2}{B}{c0} to slash, {c2}{X}{c0} for a
spin attack, and {c2}{A}{c0} to hit
the enemy in front of you.
Quick, well-timed strikes
are the key to deft
swordplay.

# ---- Oshus's sword lesson ----
@ main_isl 62 2 06dcf1a5
Just press {c2}{A}{c0} near a {c1}target{c0}
to lock on and close in for
the attack. Try it now.

@ main_isl 66 0 ce7399c7
Practice the {c1}targeted
attack{c0}: press {A} near any
target.

@ main_isl 67 0-1 e7cceb93
Now for the {c1}side slash{c0}.
Just press {c2}{B}{c0} while facing
your target.
Go! Slash at each target!

@ main_isl 71 3-4 ff45ace6
Just press {c2}{B}{c0} while facing
your target to slash
at it.
This move takes a little
practice. Press {B} to
slash!

@ main_isl 72 0 8011dc01
Yes, like that! And to keep
slashing, just press
{B} again and again!

@ main_isl 73 0 93c86833
What's that? {c2}Press {B}{c0}
while facing your target
to slash!

@ main_isl 75 0 ee01e6c4
That's not it! {c2}Press {B}
{c0}while facing your
target!

@ main_isl 68 0 748d5c47
For the {c1}spin attack{c0}, just
press {c2}{X}{c0}!

@ main_isl 74 1 68d83a6a
Just press {A} near your
targets. Try again!

@ main_isl 76 1 e6beea2d
If you're having a hard
time unleashing the move,
just press {c2}{X}{c0}!

@ main_isl 77 4 ef784a46
{c2}Press {X}{c0} to spin attack,
{NAME}.

@ main_isl 78 0 dd5759e0
Yes! Press {X} to unleash
the spin attack!

@ main_isl 79 0 81ec348d
What are you doing? You
must press {c2}{X}{c0}!

@ main_isl 41 1 d2a96978
Want to do a {c1}somersault{c0}?
Press {c2}{A}{c0} as you run, or
{c2}{A}{c0} with a way to go!

# ---- doors and things to touch ----
@ demo 77 0-1 e4bd02e3
You got a {c1}small key{c0}! It will
open a locked door.
Walk up to the door and
press {A} to unlock it!

@ system 88 1 e15c7d12
Face a door and press {A}
to open it. You can only
use it once.

@ brave 89 2 d787e2b7
Walk up to the door and
press {A}, {NAME}!

@ brave 91 1 6b896aaa
Walk up to the book and
press {c2}{A}{c0} to read it!

@ flame 14 1 64f122e1
Come on, {NAME}!
Walk up to the door and
press {c2}{A}{c0} to open it!

@ flame 151 0 87e9479d
To look at the map hanging
beside the door, walk up
and press {c2}{A}{c0}{080114000300}...

@ kaitei 56 1 73005704
Face the{c2} door{c0}, press {c2}{A}{c0},
and let's go even deeper
into the temple!

@ kaitei 91 1 9cbb3ae4
Are you ready? Then face
the {c2}door{c0} and press {c2}{A}{c0}!

@ kaitei 111 1 e2bcc527
Come on, {NAME}!
Get your courage up, face
it, and press {c2}{A}{c0}!
)RULES";

// The Korean release's (AZEK): its pages are laid out differently, so they are rules of their own. A rule is taken by its
// CRC too, so both lists can stand for one page.
const char* const kRulesKorea = R"RULES(
# ---- first steps ----

@ demo 49 0-1 93a0d829
아・・걸을 수 있겠어?

{c2}{MOVE}{c0}(으)로 걷거나
가고 싶은 장소를 {c2}클릭{c0}해 봐
--pad
아・・걸을 수 있겠어?

{c2}{MOVE}{c0}(으)로 걸을 수 있어
--phone
아・・걸을 수 있겠어?

{c2}{MOVE}{c0}(으)로 걷거나
가고 싶은 장소를 {c2}터치{c0}해 봐

@ main_isl 4 0 d2d020b5
어이 거기 너!
날 클릭하거나 옆에 와서
{c2}{A}{c0}를 눌러 봐!
--pad
어이 거기 너!
내 옆에 와서
{c2}{A}{c0}를 눌러 봐!

@ main_isl 6 0 dd0cd069
그래 이런 식으로 사람을
{c2}클릭{c0}하거나 옆에서 {c2}{A}{c0}를
누르면 얘기할 수 있어!{0aff0200014a3000}
--pad
그래 이런 식으로
사람 옆에서 {c2}{A}{c0}를 누르면
얘기할 수 있어!{0aff0200014a3000}

@ main_isl 7 3-4 e5e70f96
돌을 들어 올리려면
돌 앞에서 {c2}{A}{c0}를 눌러

던질 때는 던지고 싶은
쪽을 보고 다시 {c2}{A}{c0}를
누르면 되구{0aff0200014a3000}

@ main_isl 8 0 a17e3334
표지판이나 나무통 앞에서도
이것저것 다 {c2}{A}{c0}를 눌러 봐!

@ main_isl 0 0 d156ed51
{c1}시왕의 검{c0}을 획득했다!
적을 클릭하면 공격하고
{c2}{B}{c0}를 누르면 벤다!
--pad
{c1}시왕의 검{c0}을 획득했다!
적 앞에서 {c2}{A}{c0}로 공격하고
{c2}{B}{c0}를 누르면 벤다!

@ main_isl 45 1-2 254decb7
{c2}{B}{c0}: 베기
{c2}{X}{c0}: 회전베기
{c2}{A}{c0}: 앞에 있는 적 공격
재빠르게 이어서 누르는 것이
멋진 검술의 비결이다

# ---- the sword lesson ----

@ main_isl 62 2 95391941
방법은 간단하네
{c1}표적{c0} 가까이에서 {c2}{A}{c0}를
누르기만 하게! 해 보게!

@ main_isl 66 0 7d24065d
{c1}타겟베기{c0}라네
표적 가까이에서
{c2}{A}{c0}만 누르면 돼

@ main_isl 67 0-1 62b92021
{c1}슬라이드베기{c0}다!
표적을 바라보고
{c2}{B}{c0}를 누르는 거라네!
표적을 하나씩 베어 보게!

@ main_isl 71 4-5 3c029cfe
치고 싶은 쪽을 바라보고
{c2}{B}{c0}를 눌러 보게

생각보다 쉽진 않지만
{c2}{B}{c0}를 누르다 보면
잘될 걸세!

@ main_isl 72 0 8fc34c02
바로 그거야! {c2}{B}{c0}를 계속
누르면 연속으로 할 수 있어

@ main_isl 73 0 3e7cbd81
뭐 하는 겐가! 표적을 향해
빨리 {c2}{B}{c0}를 누르게!

@ main_isl 75 0-1 36dfb530
이런! 쓸데없는 짓 말게!
{c1}표적{c0}을 바라보고
{c2}{B}{c0}를 누르는 게야!!

@ main_isl 68 0-1 ea0f97be
{c1}회전베기{c0}라네!
{c2}{X}{c0}를 누르면
한바퀴 빙 돌면서 벤다네!

@ main_isl 74 1 33843017
표적 가까이에서 {c2}{A}{c0}를
누르기만 하면 돼!
다시 한번 해 보게!

@ main_isl 76 1 b84c5141
회전베기로 표적을 치는 거야!
어려우면 그저
{c2}{X}{c0}를 눌러 보게나!

@ main_isl 77 4 6425d20b
{NAME}!
{c2}{X}{c0}를 눌러서
{c2}한바퀴 회전{c0}하는 거라네!!

@ main_isl 78 0 b95c9ca4
잘하고 있네! {c2}{X}{c0}를
몇 번씩 누르면
연속 회전도 가능하다네!

@ main_isl 79 0 b3006e61
무슨 짓인가! {c2}{X}{c0}를 눌러
{c2}한바퀴 회전{c0}하는 게야!

@ main_isl 41 1 8c88c812
달리면서 {c2}{A}{c0}를 누르면
그 방향으로
{c1}앞구르기{c0}가 가능해!

# ---- doors and things to touch ----

@ demo 77 0-1 8b9ed0df
{c1}작은 열쇠{c0}를 획득했다!
잠긴 문을 열 수 있는 열쇠
잠겨 있는 문은
앞에서 {c2}{A}{c0}를 누르면 열린다!

@ system 88 1 8989f99c
문 앞에서 {c2}{A}{c0}를 누르면
열 수 있다!
그러나 한 번밖에 쓸 수 없다

@ brave 89 2 2ab912a0
{NAME}!
문 앞에서 {c2}{A}{c0}를 눌러 봐!

@ brave 91 1 938fb26f
책을 읽으려면 책 앞에서
{c2}{A}{c0}를 누르면 돼!

@ flame 14 1 3a6998d2
자 {NAME}!
문 앞에서 {c2}{A}{c0}를 눌러
문을 열어 봐

@ flame 151 0 3f2f218e
문 옆쪽 벽에 걸린 지도
앞에서 {c2}{A}{c0}를 누르면
열리게 되어 있어요{080114000300}・・・

@ kaitei 56 1 736dde4b
문 앞에서 {c2}{A}{c0}를 눌러서
신전의 더 안쪽으로 가 보세요!

@ kaitei 91 1 35e3865b
준비 됐어? 그럼
문 앞에서 {c2}{A}{c0}를 눌러!

@ kaitei 111 1 c40d641d
자 {NAME}
용기를 내서
{c2}{A}{c0}를 누르는 거야!
)RULES";

}  // namespace ph::dialogue
