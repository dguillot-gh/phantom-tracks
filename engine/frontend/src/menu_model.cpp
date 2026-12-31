// The in-game menu's rows (menu_model.hpp).
#include "menu_model.hpp"
#include "ntr/clock_date.hpp"
#include "renderer_choice.hpp"
#include "screen_filter.hpp"
#include "upscaler.hpp"
#include "tr.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <iterator>
#include <string>

namespace ntr {

namespace {

std::string default_key_name(int scancode) {
    if (const char* mn = mouse_key_name(scancode)) return mn;
    return scancode ? tr("Key ", "Tecla ") + std::to_string(scancode) : std::string("-");
}

// The DS clock's hour as the row shows it: the one chosen, or (Real) the computer's now, where the arrows start from.
int clock_hour(const MenuState& s) {
    if (s.clock >= 0 && s.clock <= 23) return s.clock;
    const std::time_t now = std::time(nullptr);
    const std::tm* local = std::localtime(&now);
    return local ? local->tm_hour : 12;
}

// The days after today that may still be chosen: the DS's clock ends with 2099.
int clock_last_day() {
    const std::time_t now = std::time(nullptr);
    const std::tm* local = std::localtime(&now);
    return local ? ntr::ds_clock::days_left(*local) : 0;
}

// The DS clock `hours` on from what the row shows, across midnight into the next day or back into the one before. Never
// before today at 00:00 or after the last day.
bool clock_step(MenuState& s, int hours) {
    const long at = long(s.clock >= 0 ? s.clock_days : 0) * 24 + clock_hour(s) + hours;
    if (at < 0 || at >= (long(clock_last_day()) + 1) * 24) return false;
    s.clock = int(at % 24), s.clock_days = int(at / 24);
    return true;
}

// The binding rows' and the developer rows' keys (each row's own: the manifest's, and the phone's mirror's).
const char* const kPadBindKeys[kPadSlots] = {"bind.pad.a", "bind.pad.b", "bind.pad.x", "bind.pad.y",
                                              "bind.pad.l", "bind.pad.r", "bind.pad.start", "bind.pad.select",
                                              "bind.pad.up", "bind.pad.down", "bind.pad.left", "bind.pad.right",
                                             "bind.pad.swap", "bind.pad.blow", "bind.pad.cursor", "bind.pad.save",
                                             "bind.pad.load", "bind.pad.lid", "bind.pad.shout", "bind.pad.center"};
const char* const kKeyBindKeys[kDsButtons] = {"bind.key.a", "bind.key.b", "bind.key.x", "bind.key.y",
                                              "bind.key.l", "bind.key.r", "bind.key.start", "bind.key.select",
                                              "bind.key.up", "bind.key.down", "bind.key.left", "bind.key.right"};
const char* const kDevKeys[ntr::dev::kRowCount] = {
    "dev.sandbox", "dev.sandbox_saves", "dev.sandbox_file1", "dev.sandbox_file2", "dev.states", "dev.state_list",
    "dev.jump",    "dev.overlay",       "dev.speed",         "dev.actions",       "dev.flag_diff", "dev.warp",
    "dev.warp_place", "dev.boss_rush"};
static_assert(ntr::dev::kRowCount == 14, "a developer row added: give it its key here (dev_menu.hpp's order)");

constexpr int kScales[] = {2, 4, 6, 8};
constexpr int kWideModes[] = {0, 3, 1, 2};            // the Widescreen row: 4:3 (off), 16:10, 16:9, 21:9
constexpr int kUsaLanguages[] = {-1, 1, 2, 5};        // Auto, English, French, Spanish (AZEE, BKIE)
constexpr int kEurLanguages[] = {-1, 1, 2, 3, 4, 5};  // ...and German, Italian (AZEP, BKIP)
const char* song_name(int i) {
    switch (i) {
        case 0: return tr_c("Song of Awakening", "Canto del Despertar");
        case 1: return tr_c("Song of Healing", "Canto de Curación");
        case 2: return tr_c("Song of Birds", "Canto de las Aves");
        case 3: return tr_c("Song of Light", "Canto de la Luz");
        default: return tr_c("Song of Discovery", "Canto del Descubrimiento");
    }
}

MenuRow toggle(int id, const char* key, std::string label, bool on, std::string help) {
    MenuRow r;
    r.id = id, r.key = key, r.label = std::move(label), r.help = std::move(help);
    r.kind = RowKind::Toggle;
    r.choices = {tr("Off", "No"), tr("On", "Sí")};
    r.chosen = on ? 1 : 0;
    r.enabled = {true, true};
    return r;
}

MenuRow choice(int id, const char* key, std::string label, std::vector<std::string> choices, int chosen,
               std::string help, std::vector<bool> enabled = {}) {
    MenuRow r;
    r.id = id, r.key = key, r.label = std::move(label), r.help = std::move(help);
    r.kind = RowKind::Choice;
    if (enabled.empty()) enabled.assign(choices.size(), true);
    r.choices = std::move(choices);
    r.enabled = std::move(enabled);
    r.chosen = chosen;
    return r;
}

// A level in percent, in steps of ten.
MenuRow slider(int id, const char* key, std::string label, int percent, std::string help) {
    static const std::vector<std::string> kPercentSteps = {"0%",  "10%", "20%", "30%", "40%", "50%",
                                                           "60%", "70%", "80%", "90%", "100%"};
    MenuRow r = choice(id, key, std::move(label), kPercentSteps, std::clamp((percent + 5) / 10, 0, 10), std::move(help));
    r.kind = RowKind::Slider;
    return r;
}

MenuRow action(int id, const char* key, std::string label, std::string verb, std::string help,
               Applies applies = Applies::Action) {
    MenuRow r;
    r.id = id, r.key = key, r.label = std::move(label), r.help = std::move(help), r.verb = std::move(verb);
    r.kind = RowKind::Action;
    r.choices = {r.verb};
    r.enabled = {true};
    r.applies = applies;
    r.kept = Kept::Nothing;
    return r;
}

MenuRow info(int id, const char* key, std::string label, std::string value) {
    MenuRow r;
    r.id = id, r.key = key, r.label = std::move(label), r.value = std::move(value);
    r.kind = RowKind::Info;
    r.applies = Applies::Nothing;
    r.kept = Kept::Nothing;
    return r;
}

std::string binding_text(const ButtonMap& m, int ds, bool keys, const std::array<int, 4>& face) {
    if (!keys) {
        // (a face button: its letter on this controller, and where it is, as the letters move between controllers)
        const int p = slot_pad(m, ds);
        const std::string word = pad_label(face, p);
        if (p >= kPadSouth && p <= kPadNorth && word != pad_short(p)) {
            std::string where = pad_short(p);
            where[0] = char(where[0] - 'A' + 'a');
            return word + " (" + where + ")";
        }
        return word;
    }
    std::string t = menu_key_name(m.key[size_t(ds)]);
    if (ds == kDsSelect && m.select_key2) t += ", " + menu_key_name(m.select_key2);
    return t;
}

// The screen swap's and the blow's controller buttons in words, as the binding rows show them.
std::string swap_button(const MenuState& s) { return pad_label(s.pad_face, s.buttons.swap_pad); }
std::string blow_button(const MenuState& s) { return pad_label(s.pad_face, s.buttons.blow_pad); }

void game_rows(const MenuState& s, std::vector<MenuRow>& out) {
    const bool ph = s.game == MenuGame::PhantomHourglass;
    {
        MenuRow r = action(kRowResume, "game.resume", tr("Resume", "Continuar"), tr("Resume", "Continuar"),
                           tr("Back to the game. Nothing is changed.", "Vuelve al juego. No cambia nada."),
                           Applies::Nothing);
        r.section = tr("PLAY", "JUGAR");
        out.push_back(std::move(r));
    }
    // (the DS lid's action: some puzzles need it and no controller button does it, so it is here, where it is found)
    out.push_back(action(kRowLid, "game.lid", tr("Close the DS", "Cerrar la DS"), tr("Close", "Cerrar"),
                         ph ? tr("Back to the game with the DS shut for a moment and opened again. Some puzzles need "
                                 "it. The Temple of the Ocean King's sun crest: check the crest, open the Southwestern "
                                 "Sea Chart from there, then close the DS.",
                                 "Vuelve al juego con la DS cerrada un instante y abierta de nuevo. Algunos acertijos "
                                 "lo necesitan. El emblema del sol del Templo del Rey del Mar: examina el emblema, abre "
                                 "desde ahí la carta náutica del suroeste y cierra la DS.")
                            : tr("Back to the game with the DS shut for a moment and opened again, which puts it to "
                                 "sleep and wakes it.",
                                 "Vuelve al juego con la DS cerrada un instante y abierta de nuevo, lo que la suspende "
                                 "y la despierta.")));
    {
        MenuRow r = action(kRowContinue, "game.continue", tr("Continue", "Seguir"),
                           tr("Load", "Cargar"),
                           s.resume_time.empty()
                               ? tr("Loads the moment you last quit or left the game. There is none yet: it is written "
                                    "when you quit.",
                                    "Carga el momento en que saliste por última vez. Aún no hay ninguno: se guarda "
                                    "al salir.")
                               : tr("Loads the moment you last quit (", "Carga el momento en que saliste (") +
                                     s.resume_time +
                                     tr("). It asks first: what you did since then is lost.",
                                        "). Pregunta antes: lo que hiciste desde entonces se pierde."));
        if (s.resume_time.empty())
            r.reason = tr("Nothing to continue yet: it is written when you quit.",
                          "Aún no hay nada para seguir: se guarda al salir.");
        else r.value = s.resume_time;
        r.confirm = tr("Go back to the moment you last quit (", "¿Volver al momento en que saliste (") + s.resume_time +
                    tr(")? What you did since then is lost.", ")? Lo que hiciste desde entonces se pierde.");
        r.confirm_verb = tr("Load", "Cargar");
        out.push_back(std::move(r));
    }
    out.push_back(action(kRowReport, "game.report", tr("Report a bug", "Reportar un error"),
                         tr("Report", "Reportar"),
                         tr("Saves the moment, writes a report with the log and opens the issue page, so you can say "
                            "what went wrong. Leaves full screen.",
                            "Guarda el momento, escribe un informe con el registro y abre la página de errores para "
                            "que cuentes qué falló. Sale de pantalla completa.")));
    {
        MenuRow r = action(kRowQuit, "game.quit", tr("Quit the game", "Salir del juego"), tr("Quit", "Salir"),
                           tr("Closes the game. Where you are is kept: Continue (or F9) brings you back here.",
                              "Cierra el juego. Se guarda dónde estás: Seguir (o F9) te trae de vuelta aquí."));
        r.danger = true;
        r.confirm = tr("Quit the game? Continue brings you back to this moment.",
                       "¿Salir del juego? Seguir te devuelve a este momento.");
        if (s.dev.boss_rush_active) {  // (a run is not kept: the game was on a copy of the save)
            r.help = tr("Closes the game and ends this Boss Rush. Your own save is not touched.",
                        "Cierra el juego y termina este Boss Rush. Tu partida no cambia.");
            r.confirm = tr("Quit the game? This Boss Rush ends here. Your own save is not touched.",
                           "¿Salir del juego? Este Boss Rush termina aquí. Tu partida no cambia.");
        }
        r.confirm_verb = tr("Quit", "Salir");
        out.push_back(std::move(r));
    }
    {
        const int* codes = s.europe ? kEurLanguages : kUsaLanguages;
        const int count = s.europe ? 6 : 4;
        int chosen = -1;
        for (int i = 0; i < count; i++)
            if (codes[i] == s.language) chosen = i;
        std::vector<std::string> names = s.europe
            ? std::vector<std::string>{tr("Auto", "Auto"), tr("English", "Inglés"), tr("French", "Francés"),
                                       tr("German", "Alemán"), tr("Italian", "Italiano"), tr("Spanish", "Español")}
            : std::vector<std::string>{tr("Auto", "Auto"), tr("English", "Inglés"), tr("French", "Francés"),
                                       tr("Spanish", "Español")};
        MenuRow r = choice(kRowLanguage, "game.language", tr("Language", "Idioma"), names, chosen,
                           tr("The language the game speaks. Auto follows your system. The game reads it as it starts, "
                              "so it applies on the next launch (not Continue).",
                              "El idioma del juego. Auto sigue el del sistema. El juego lo lee al arrancar, "
                              "así que aplica en el próximo inicio (no en Seguir)."));
        r.section = tr("GAME", "JUEGO");
        r.badge = "RESTART";
        r.applies = Applies::NextLaunch;
        out.push_back(std::move(r));
    }
    out.push_back(choice(kRowAutosave, "game.autosave", tr("Autosave", "Autoguardado"),
                         {tr("Off", "No"), "5 min", "10 min", "15 min", "30 min"}, autosave_choice(s.autosave),
                         tr("Keeps a state by itself after this much play. The last three are in States, apart from your "
                            "slots and the game's own saves.",
                            "Guarda un estado solo tras este tiempo de juego. Los tres últimos están en Estados, aparte de "
                            "tus ranuras y de las partidas del juego.")));
    {
        MenuRow r;
        r.id = kRowClock, r.key = "game.clock", r.label = tr("DS clock", "Reloj de la DS");
        r.kind = RowKind::Stepper;
        char buf[48];
        if (s.clock_days > 0) std::snprintf(buf, sizeof buf, tr_c("Day +%d, %02d:00", "Día +%d, %02d:00"), s.clock_days, clock_hour(s));
        else std::snprintf(buf, sizeof buf, "%02d:00", clock_hour(s));
        const std::string real = tr("Real", "Real"), fix = tr("Fix", "Fijar");
        const std::string shown = s.clock >= 0 ? std::string(buf) : real;
        r.choices = {"<", shown, ">", s.clock >= 0 ? real : fix};
        MenuState back = s, on = s;  // (no way before today at 00:00, nor past the DS clock's last day)
        r.enabled = {clock_step(back, -1), false, clock_step(on, 1), true};
        r.value = shown;
        r.verb = s.clock >= 0 ? real : fix;
        r.help = tr("The DS's clock: Real follows your system clock, or Left and Right choose an hour, past 23:00 into the "
                    "next day. Time goes on from there. A switches between Real and the chosen hour. Going back to Real is "
                    "safe: shops and prices count it as a new day.",
                    "El reloj de la DS: Real sigue el reloj del sistema, o Izquierda y Derecha eligen una hora, y tras las "
                    "23:00 el día siguiente. El tiempo sigue desde ahí. A cambia entre Real y la hora elegida. Volver a Real "
                    "es seguro: para las tiendas y los precios es un día nuevo.");
        r.applies = Applies::AtOnce;
        out.push_back(std::move(r));
        MenuState next = s;
        MenuRow day = action(kRowClockNext, "game.clock_next", tr("Next day", "Día siguiente"), tr("Go", "Ir"),
                             tr("The DS's clock goes on to the next day, at the hour shown above. Shops have new goods and "
                                "prices the next time you go in; letters that take a day come.",
                                "El reloj de la DS pasa al día siguiente, a la hora de arriba. Las tiendas tienen género y "
                                "precios nuevos la próxima vez que entres; llegan las cartas que tardan un día."),
                             Applies::AtOnce);
        day.enabled = {clock_step(next, 24)};
        day.kept = Kept::Settings;
        out.push_back(std::move(day));
    }
    out.push_back(toggle(kRowMenuPause, "game.menu_pause", tr("Pause in this menu", "Pausar en este menú"),
                         s.menu_pause,
                         tr("The game waits while this menu is open. Off: it keeps running behind the menu, so a change "
                            "shows live (the game still gets no buttons).",
                            "El juego espera mientras este menú está abierto. No: sigue corriendo detrás del menú, "
                            "para ver cambios en vivo (el juego no recibe botones).")));
    out.push_back(choice(kRowTextSpeed, "game.text_speed", tr("Text speed", "Velocidad del texto"),
                         {tr("Normal", "Normal"), tr("Fast", "Rápida"), tr("Faster", "Más rápida")},
                         std::clamp(s.text_speed, 0, 2),
                         tr("How fast the game types its messages. Normal is as on the DS; pauses and page ends always are.",
                            "Con qué rapidez escribe el juego sus mensajes. Normal es como en la DS; las pausas y los finales de página siempre lo son.")));
    out.push_back(toggle(kRowDizziness, "game.dizziness", tr("Dizziness", "Mareo"), s.dizziness,
                         tr("As on the DS: many rolls or spin attacks in a row leave Link dazed. Off: he never gets dizzy.",
                            "Como en la DS: muchas volteretas o ataques giratorios seguidos marean a Link. No: nunca se marea.")));
    if (ph) {
        out.push_back(toggle(kRowHeroMode, "game.hero_mode", tr("Hero Mode", "Modo héroe"), s.hero_mode,
                             tr("Double damage to Link and no recovery hearts dropped in the world. Off: normal difficulty.",
                                "Daño doble para Link y sin corazones de recuperación en el mundo. No: dificultad normal.")));
    }
    if (ph) {
        MenuRow r = toggle(kRowShip, "ship.controls", tr("Ship controller controls", "Controles del barco con mando"),
                           (s.boat & 1) != 0,
                           tr("At sea, the ship on buttons, keys and the mouse: go and stop, jump, fire the cannon at the "
                              "crosshair, the chart and the view. On foot nothing changes.",
                              "En el mar, el barco con botones, teclas y ratón: avanzar y frenar, saltar, disparar "
                              "el cañón a la mira, la carta y la cámara. A pie nada cambia."));
        r.section = tr("SHIP", "BARCO");
        out.push_back(std::move(r));
        r = choice(kRowSailSpeed, "ship.sail_speed", tr("Sailing speed", "Velocidad del barco"),
                   {tr("Normal", "Normal"), "1.5x", "2x"},
                   std::clamp(s.sail_speed, 0, 2),
                   tr("How fast the ship sails: 1.5 or 2 times its own speed.",
                                 "Qué tan rápido navega el barco: 1.5 o 2 veces su velocidad."),
                   {true, true, true});
        out.push_back(std::move(r));
        out.push_back(choice(kRowSeaCam, "ship.sea_camera", tr("Sea camera", "Cámara en el mar"),
                             {tr("Normal", "Normal"), tr("Inverted", "Invertida")},
                             s.sea_cam_invert ? 1 : 0,
                             tr("Which way the camera turns at sea. (The field's Free camera is under Controls.)",
                                "Hacia dónde gira la cámara en el mar. (La Cámara libre del campo está en Controles.)")));
        out.push_back(toggle(kRowGoron, "goron.direct", tr("Gongoron on buttons", "Gongoron con botones"), s.goron_direct,
                             tr("Where Gongoron is with you: a tap of LT (R on the keyboard) swaps with him, and B rolls him at an enemy. No tap on his portrait needed.",
                                "Donde Gongoron te acompaña: un toque de LT (R en el teclado) cambia con él, y B lo hace rodar contra un enemigo. Sin tocar su retrato.")));
        r = toggle(kRowFreeSailing, "ship.free_sailing", tr("Free sailing", "Navegación libre"),
                   s.free_sailing,
                   tr("Steer the ship directly at sea without drawing a route on the Sea Chart; hold Stop to back up (classic route mode when off).",
                                 "Dirige el barco directamente en el mar sin trazar una ruta en la carta náutica; mantén Parar para retroceder (modo ruta clásica si está desactivado)."));
        out.push_back(std::move(r));
        const bool free_sea = s.free_sailing;
        r = toggle(kRowSailingCalls, "ship.sailing_calls", tr("Linebeck's sailing calls", "Avisos de Linebeck al navegar"),
                   !free_sea || s.sailing_calls,
                   tr("\"Hard turn to port!\" and such while you steer. The story, warnings and hits are always heard. "
                      "Always on without Free sailing.",
                      "«¡Todo a babor!» y similares mientras diriges el barco. La historia, las advertencias y los golpes se oyen siempre. "
                      "Siempre activados sin Navegación libre."));
        if (!free_sea) r.reason = tr("Always on without Free sailing.", "Siempre activados sin Navegación libre.");
        out.push_back(std::move(r));
    } else {
        const bool on = (s.train & 1) != 0;
        MenuRow r = toggle(kRowTrain, "train.controls", tr("Train button controls", "Controles del tren con botones"), on,
                           tr("The train on buttons, keys and the mouse: the triggers work the lever; the switch, the whistle, "
                              "the cannon and the rail map have the buttons and keys of the launcher's Controller Mapping.",
                              "El tren con botones, teclas y ratón: los gatillos manejan la palanca; el desvío, el silbato, "
                              "el cañón y el mapa de vías tienen los botones y teclas de Controller Mapping del lanzador."));
        r.section = tr("TRAIN", "TREN");
        out.push_back(std::move(r));
        // (a patched ROM: the patch has its own speeds)
        r = choice(kRowTrainSpeed, "train.speed", tr("Train speed", "Velocidad del tren"), {tr("Normal", "Normal"), "1.5x", "2x"},
                   s.rom_patched ? 0 : std::clamp(s.train_speed, 0, 2),
                   tr("How fast the train goes: 1.5 or 2 times its own speed. 1st gear keeps to the speed limit signs. Holding L or R "
                      "still boosts it, with Button actions on.",
                      "Qué tan rápido va el tren: 1.5 o 2 veces su velocidad. La 1.ª marcha respeta las señales de límite. Mantener L o R "
                      "sigue dando un turbo, con Acciones con botones."),
                   {true, !s.rom_patched, !s.rom_patched});
        if (s.rom_patched) r.reason = tr("The patched game has its own train speeds.", "El juego parcheado tiene sus propias velocidades.");
        out.push_back(std::move(r));
        r = toggle(kRowTrainDetent, "train.detent", tr("Stop before reverse", "Parar antes de retroceder"),
                   (s.train & 2) != 0,
                   tr("Pulling the lever back stops the train at Stop first; pull again to go into reverse.",
                      "Al tirar de la palanca hacia atrás, el tren frena en Parar primero; tira de nuevo para retroceder."));
        if (!on) r.reason = tr("Needs Train button controls.", "Requiere Controles del tren con botones.");
        out.push_back(std::move(r));
        r = toggle(kRowTrainQueue, "train.queue", tr("Choose switch ahead", "Elegir desvío por adelantado"),
                   (s.train & 4) != 0,
                   tr("Set the next track switch before you reach it: the train takes it when it gets there.",
                      "Prepara el siguiente desvío antes de llegar: el tren lo toma al pasar."));
        if (!on) r.reason = tr("Needs Train button controls.", "Requiere Controles del tren con botones.");
        out.push_back(std::move(r));
        MenuRow song;
        song.id = kRowFluteSong, song.key = "flute.song", song.label = tr("Play a song", "Tocar un canto");
        song.kind = RowKind::Stepper;
        const int at = std::clamp(s.flute_song, 0, 4);
        song.choices = {"<", song_name(at), ">", tr("Play", "Tocar")};
        song.enabled = {true, false, true, true};  // (the name only shows the pick)
        song.value = song_name(at);
        song.verb = tr("Play", "Tocar");
        song.help = tr("Left and Right pick a song; A plays it and closes the menu. Only while the flute is out.",
                       "Izquierda y Derecha eligen un canto; A lo toca y cierra el menú. Solo con la flauta afuera.");
        song.applies = Applies::Action;
        song.kept = Kept::Session;
        song.section = tr("SPIRIT FLUTE", "FLAUTA TERRENAL");
        out.push_back(std::move(song));
        // Phantom Zelda (st_zelda.hpp; the Zelda key is on the Keyboard keys page): the USA release's only.
        r = choice(kRowZeldaMove, "zelda.move", tr("Phantom Zelda controls", "Controles de Phantom Zelda"),
                   {tr("Drawn path (DS)", "Ruta trazada (DS)"), tr("Free move", "Movimiento libre"), tr("Direct", "Directo")},
                   s.zelda_ok ? std::clamp(s.zelda_move, 0, 2) : 0,
                   tr("The Zelda key (or a controller's LT) with the stick: Drawn path draws her path, Free move "
                      "hands her the stick with a tap. In Drawn path a tap turns the view. LT + D-pad Down or G calls her, LT + D-pad "
                      "Up or Shift + G has her stay. Direct swaps to her with a tap, with every order on buttons, keys or the mouse.",
                      "La tecla Zelda (o LT en el mando) con la palanca: Ruta trazada dibuja su camino, "
                      "Movimiento libre le pasa la palanca con un toque. En Ruta trazada un toque gira la cámara. LT + Abajo en la cruceta o G la llama; LT + Arriba o "
                      "Mayús + G hace que se quede. Directo cambia a ella con un toque, con todas las órdenes en botones, teclas o ratón."));
        r.section = "PHANTOM ZELDA";
        if (!s.zelda_ok) {
            r.enabled = {true, false, false};
            r.reason = tr("USA release only: the DS's stylus on this Europe ROM.",
                          "Solo edición EE. UU.: el lápiz de la DS en esta ROM europea.");
        }
        out.push_back(std::move(r));
    }
}

void display_rows(const MenuState& s, std::vector<MenuRow>& out) {
    MenuRow r = choice(kRowScreen, "display.screen", tr("Screen", "Pantalla"),
                       {tr("Touch", "Táctil"), tr("Top", "Superior"), tr("Both", "Ambas"), tr("Single", "Única"),
                        tr("Auto", "Auto")},
                       int(s.layout),
                       tr("Which DS screen fills the window: the touch screen, the top screen, both, one over the other, "
                          "Single: both made into one picture, or Auto: chosen dynamically from what the game shows. "
                          "With one screen the other shows as the minimap.",
                          "Qué pantalla de la DS llena la ventana: la táctil, la superior, ambas (una sobre otra), "
                          "Única: ambas en una sola imagen, o Auto: elegida según lo que muestra el juego. Con una "
                          "pantalla, la otra se ve como minimapa.") +
                           (s.buttons.swap_pad < 0 ? std::string()
                                                   : " " + swap_button(s) +
                                                         tr(" swaps them while you play; held, it shows or hides the minimap.",
                                                            " las intercambia al jugar; mantenido, muestra u oculta el minimapa.")));
    r.section = tr("SCREENS", "PANTALLAS");
    out.push_back(std::move(r));
    // (A boss fight the DS splits over both screens, as the Screen setting shows it or as one picture from one camera
    // taking in both, in any layout but Both: single_screen.hpp's one_camera_on, ntr/seam_camera.h. One camera needs a
    // GPU renderer.)
    out.push_back(choice(kRowTwoScreen, "display.two_screen", tr("Two-screen scenes", "Escenas en dos pantallas"),
                         {tr("Two halves", "Dos mitades"), tr("One camera", "Una cámara")},
                         (s.layout == Layout::Single ? s.single_one_camera : s.one_camera) ? 1 : 0,
                         s.layout == Layout::Single
                             ? (renderer_choice::kIsMetal
                                    ? tr("A scene on both screens (boss fights, some cutscenes): one wide picture from one camera, "
                                         "or its two halves joined (needs Metal).",
                                         "Una escena en ambas pantallas (jefes, algunas escenas): una sola imagen amplia con una "
                                         "cámara, o sus dos mitades unidas (requiere Metal).")
                                    : tr("A scene on both screens (boss fights, some cutscenes): one wide picture from one camera, "
                                         "or its two halves joined (needs OpenGL).",
                                         "Una escena en ambas pantallas (jefes, algunas escenas): una sola imagen amplia con una "
                                         "cámara, o sus dos mitades unidas (requiere OpenGL)."))
                             : (renderer_choice::kIsMetal
                                    ? tr("A boss fight on both screens: as the Screen setting shows it, or as one wide picture from "
                                         "one camera, the HUD at its edges, whatever the Screen setting but Both (needs Metal).",
                                         "Un jefe en ambas pantallas: como indica Pantalla, o como una sola imagen amplia con "
                                         "una cámara y el HUD en los bordes, salvo en Ambas (requiere Metal).")
                                    : tr("A boss fight on both screens: as the Screen setting shows it, or as one wide picture from "
                                         "one camera, the HUD at its edges, whatever the Screen setting but Both (needs OpenGL).",
                                         "Un jefe en ambas pantallas: como indica Pantalla, o como una sola imagen amplia con "
                                         "una cámara y el HUD en los bordes, salvo en Ambas (requiere OpenGL)."))));
#ifndef __SWITCH__
    r = toggle(kRowFullscreen, "display.fullscreen", tr("Fullscreen", "Pantalla completa"), s.fullscreen,
               tr("The game fills the whole display. F11 or Alt+Enter does it too.",
                  "El juego llena toda la pantalla. F11 o Alt+Enter también lo hace."));
    r.badge = "PC";
    out.push_back(std::move(r));
#endif
    r = choice(kRowStretch, "display.stretch", tr("Picture size", "Tamaño de imagen"),
               {tr("Fit", "Ajustar"), tr("Stretch", "Estirar")}, s.stretch ? 1 : 0,
               tr("Fit keeps the picture's shape, with black bars if needed. Stretch fills the whole screen, so things "
                  "look wider or taller. Auto's big-and-small view and multi-picture Single scenes stay Fit.",
                  "Ajustar mantiene la forma de la imagen, con barras negras si hace falta. Estirar llena toda la "
                  "pantalla, haciendo que se vea más ancha o alta. La vista grande y pequeña de Auto y las escenas "
                  "de varias imágenes en Única siguen en Ajustar."));
    out.push_back(std::move(r));
    r = choice(kRowPicture, "display.picture", tr("Pixel scaling", "Escalado de píxeles"),
               {tr("Sharp", "Nítida"), tr("Smooth", "Suave")}, s.smooth ? 1 : 0,
               tr("Sharp keeps the DS's pixels square; Smooth blends them as they are scaled up.",
                  "Nítida mantiene cuadrados los píxeles de la DS; Suave los suaviza al ampliarlos."));
    r.section = tr("PICTURE", "IMAGEN");
    out.push_back(std::move(r));
    r = toggle(kRowMinimap, "display.minimap", tr("Minimap", "Minimapa"), s.minimap,
               tr("The screen not shown, small in a corner: drag it to move it, click it to swap the screens (in Single, to "
                  "look at the map). Not with both screens shown. F6 turns it on and off.",
                  "La pantalla oculta, pequeña en una esquina: arrástrala para moverla, haz clic para intercambiarlas (en "
                  "Única, para mirar el mapa). No aplica con Ambas pantallas. F6 lo activa y desactiva."));
    r.section = tr("MINIMAP", "MINIMAPA");
    out.push_back(std::move(r));
    r = action(kRowMinimapEdit, "display.minimap_edit", tr("Move and resize minimap", "Mover y ajustar minimapa"),
               tr("Open", "Abrir"),
               tr("Closes this menu and lets you place the minimap: stick or D-pad moves it, L and R size it, A keeps it, "
                  "B puts it back, Y resets it.",
                  "Cierra este menú y te deja ubicar el minimapa: palanca o cruceta lo mueven, L y R lo escalan, A "
                  "lo guarda, B lo devuelve, Y lo reinicia."));
    if (!s.minimap) r.reason = tr("Turn the Minimap on first.", "Activa primero el Minimapa.");
    else if (s.layout == ntr::Layout::Both)
        r.reason = tr("No minimap while both screens are shown.", "Sin minimapa mientras se muestran ambas pantallas.");
    else if (s.layout == ntr::Layout::Single)
        r.reason = tr("In Single, drag the minimap itself.", "En Única, arrastra el propio minimapa.");
    else if (s.layout == ntr::Layout::Auto) r.reason = tr("No minimap with Auto.", "Sin minimapa con Auto.");
    out.push_back(std::move(r));
    r = choice(kRowFps, "display.fps", tr("FPS counter", "Contador FPS"),
               {tr("Off", "No"), tr("Top left", "Arriba izq."), tr("Top right", "Arriba der."),
                tr("Bottom left", "Abajo izq."), tr("Bottom right", "Abajo der.")},
               s.fps ? s.fps_corner + 1 : 0,
               tr("The game's frames a second, in a corner of the picture. F4 shows and hides it.",
                  "Los cuadros por segundo del juego en una esquina de la imagen. F4 lo muestra y oculta."));
    r.section = tr("COUNTER", "CONTADOR");
    out.push_back(std::move(r));
    if (s.game == MenuGame::PhantomHourglass) {  // (Spirit Tracks has no trophies yet)
        r = toggle(kRowTrophyPopups, "display.trophy_popups", tr("Achievement pop-ups", "Avisos de logros"), s.trophy_popups,
                   tr("The banner at the top as you unlock an achievement. Off: no banner; it is unlocked all the same, on the Trophies tab.",
                      "El aviso arriba al desbloquear un logro. Desactivado: sin aviso; se desbloquea igual, en la pestaña Trofeos."));
        r.section = tr("TROPHIES", "TROFEOS");
        out.push_back(std::move(r));
    }
}

// What makes the game easier to play or to read, gathered from the other tabs: each of these settings is here only.
// The same order in both games; a row only one of them has is missing in the other.
void accessibility_rows(const MenuState& s, std::vector<MenuRow>& out) {
    const std::string help = tr("HELP IN THE GAME", "AYUDA EN EL JUEGO");
    if (s.game == MenuGame::PhantomHourglass) {
        MenuRow r = toggle(kRowAutoPuzzles, "puzzle.auto_solve", tr("Auto Puzzle Solve", "Resolver puzles automáticamente"),
                             s.auto_puzzles,
                             tr("With a controller or the keyboard, touch screen puzzles (the first sea chart, the map in Astrid's basement) solve themselves. "
                                "Off: the pointer comes up there, to do them by hand.",
                                "Con mando o teclado, los puzles de la pantalla táctil (la primera carta náutica, el mapa del sótano de Astrid) se resuelven "
                                "solos. Desactivado: aparece el puntero para hacerlos a mano."));
        r.section = help;
        out.push_back(std::move(r));
        out.push_back(toggle(kRowFishing, "ship.fishing_assist", tr("Fishing assist", "Ayuda de pesca"), s.fishing_assist,
                             tr("With a fish on the line, hold A: it reels, keeps the line safe and lets go in time. You set the hook.",
                                "Con un pez en el anzuelo, mantén A: recoge, cuida el sedal y suelta a tiempo. Tú lo enganchas.")));
        out.push_back(toggle(kRowAutoHourglass, "fight.auto_hourglass", tr("Auto hourglass", "Reloj de arena automático"),
                             s.auto_hourglass,
                             tr("In the last fights, with the Phantom Sphere ready: LT (a quick tap, with Lock-on), the R key or a tap on its icon stops time, "
                                "the hourglass drawn for you.",
                                "En los últimos combates, con la esfera espectral lista: LT (un toque breve, con Fijar objetivo), la tecla R o un toque en su icono "
                                "detienen el tiempo; el reloj de arena se dibuja solo.")));
    } else {
        MenuRow r = toggle(kRowAutoBlow, "flute.blow", tr("Auto Blow", "Soplo automático"), s.auto_blow,
                             tr("While you hold the flute's pipes, Link blows by himself: slide to pick a note, lift to stop.",
                                "Mientras mantienes los tubos de la flauta, Link sopla solo: desliza para elegir una nota, suelta para parar."));
        r.section = help;
        out.push_back(std::move(r));
        out.push_back(toggle(kRowAutoDuet, "flute.duet", tr("Auto Duet", "Dueto automático"), s.auto_duet,
                             tr("In a duet with a Lokomo, the Spirit Flute plays your part by itself.",
                                "En un dueto con un Lokomo, la Flauta Terrenal toca tu parte sola.")));
        MenuRow fb = toggle(kRowFluteButtons, "flute.buttons", tr("Flute buttons", "Botones de la flauta"),
                            s.flute_buttons_ok ? s.flute_buttons : false,
                            tr("Each pipe has its own button, shown on the pipes.",
                               "Cada tubo tiene su botón, mostrado en los tubos."));
        if (!s.flute_buttons_ok) {
            fb.enabled = {true, false};
            fb.reason = tr("USA release only: flute hooks are missing on this Europe ROM.",
                           "Solo edición EE. UU.: faltan los ganchos de la flauta en esta ROM europea.");
        }
        out.push_back(std::move(fb));
    }
    out.push_back(choice(kRowItemHold, "controls.item_hold", tr("Item ready (L / R)", "Objeto listo (L / R)"),
                         {tr("Hold", "Mantener"), tr("Toggle", "Alternar")}, s.item_hold,
                         tr("Hold: the item is ready while L or R is held. Toggle: a press makes it ready until the next.",
                            "Mantener: el objeto está listo mientras mantienes L o R. Alternar: un toque lo activa hasta el siguiente.")));
    MenuRow text = toggle(kRowHdText, "display.hd_text", tr("HD text and menus", "Texto y menús HD"), s.hd_text,
                         renderer_choice::kIsMetal
                             ? tr("The game's dialogue as sharp, smooth text. With the Metal renderer, also hearts, icons, the menu bar and title cards.",
                                  "Los diálogos del juego como texto nítido. Con el renderizador Metal, también corazones, iconos, la barra del menú y los letreros.")
                             : tr("The game's dialogue as sharp, smooth text. With the OpenGL renderer, also hearts, icons, the menu bar and title cards.",
                                  "Los diálogos del juego como texto nítido. Con el renderizador OpenGL, también corazones, iconos, la barra del menú y los letreros."));
    text.section = tr("TEXT AND HINTS", "TEXTO Y PISTAS");
    text.badge = "BETA";
    out.push_back(std::move(text));
    out.push_back(toggle(kRowSubtitles, "display.subtitles", tr("Subtitles (top screen text)", "Subtítulos (texto de la pantalla superior)"),
                         s.subtitles,
                         tr("While the top screen is hidden, its dialogue is shown on the touch screen as subtitles.",
                            "Cuando la pantalla superior está oculta, sus diálogos se muestran como subtítulos en la táctil.")));
    out.push_back(toggle(kRowMinimapHints, "display.minimap_hints", tr("Minimap hints", "Ayudas del minimapa"), s.minimap_hints,
                         tr("In Single, the Map and Hide buttons shown beside the minimap. Off hides them; their keys and the "
                            "minimap itself still work.",
                            "En Única, los botones Map y Hide junto al minimapa. Desactivado los oculta; sus teclas y el "
                            "propio minimapa siguen funcionando.")));
    out.push_back(toggle(kRowVehicleHints, "display.vehicle_hints",
                         tr("Ship and train hints", "Ayudas del barco y el tren"),
                         s.vehicle_hints,
                         s.game == MenuGame::PhantomHourglass
                             ? tr("At sea, your buttons beside the ship's own controls: Go, Stop, Menu, Jump and Route. On foot, a line while a boomerang is aimed at targets.",
                                  "En el mar, tus botones junto a los controles del barco: avanzar, parar, menú, salto y ruta. A pie, una línea al apuntar el bumerán a varios objetivos.")
                             : tr("On the train, your buttons beside its own controls: the lever, the whistle, Route, Menu and the rail switch. On foot, a line while a boomerang is aimed at targets.",
                                  "En el tren, tus botones junto a sus controles: la palanca, el silbato, la ruta, el menú y el cambio de vía. A pie, una línea al apuntar el bumerán a varios objetivos.")));
    if (s.button_text_rules) {
        MenuRow bt = toggle(kRowButtonText, "controls.button_text", tr("Button names in text", "Botones en textos"),
                            s.button_text,
                            tr("With Button actions, the game's instructions for the stylus name the buttons and keys "
                               "that do it instead.",
                               "Con Acciones con botones, las instrucciones del juego para el lápiz nombran los botones "
                               "y teclas correspondientes."));
        out.push_back(std::move(bt));
    }
    MenuRow bi = toggle(kRowButtonIcons, "controls.button_icons", tr("Button icons", "Iconos de botones"),
                        s.button_icons,
                        tr("Buttons and keys as icons, by the controller in use (Xbox, PlayStation, Nintendo) or the "
                           "keyboard: in the game's text with Button names in text, the action prompt, the hints on "
                           "screen and this menu. Off: their names.",
                           "Botones y teclas como iconos según el mando en uso (Xbox, PlayStation, Nintendo) o teclado: "
                           "en los textos del juego, el aviso de acción, las pistas y este menú. No: sus nombres."));
    out.push_back(std::move(bi));
    // The action prompt and its style: they label what A will do, so they live with the button names.
    // Both games (ph_prompt.hpp, st_prompt.hpp).
    MenuRow r = toggle(kRowActionPrompt, "display.action_prompt", tr("Action prompt", "Aviso de acción"),
               s.action_prompt,
               tr("Speak, Read, Lift or Open over what is in front of Link, as A would do it.",
                  "Hablar, Leer, Levantar o Abrir sobre lo que está frente a Link, como haría A."));
    out.push_back(std::move(r));
    r = choice(kRowPromptStyle, "display.prompt_style", tr("Prompt style", "Estilo del aviso"),
               {tr("Game bubble", "Globo del juego"), tr("Smooth bubble", "Globo suave"),
                tr("Dark bubble", "Globo oscuro"), tr("No box", "Sin cuadro")},
               s.prompt_style,
               tr("How the action prompt looks: the game's own speech bubble, a smooth one, a dark one, or outlined words alone.",
                  "Cómo se ve el aviso de acción: el globo del juego, uno suave, uno oscuro o solo texto con contorno."));
    if (!s.action_prompt) r.reason = tr("Turn the Action prompt on first.",
                                        "Activa primero el Aviso de acción.");
    out.push_back(std::move(r));
}

void graphics_rows(const MenuState& s, std::vector<MenuRow>& out) {
#ifdef __SWITCH__
    const bool deko = s.gpu && !s.compute;
    MenuRow r = choice(kRowRenderer, "graphics.renderer", tr("Renderer", "Renderizador"),
                       {"Software", "GPU"}, deko && !s.gpu_failed ? 1 : 0,
                       tr("Software draws the 3D as the DS does. GPU draws it on the Switch's graphics chip, and can draw "
                          "it sharper.",
                          "Software dibuja el 3D como la DS. GPU lo dibuja en el chip gráfico de la Switch y puede "
                          "dibujarlo más nítido."));
    r.section = tr("RENDERER", "RENDERIZADOR");
    if (s.gpu_failed)
        r.help += tr(" The GPU renderer could not start, so the game is on Software.",
                     " El renderizador GPU no pudo iniciar, así que el juego sigue en Software.");
    out.push_back(std::move(r));
    r = choice(kRowResolution, "graphics.resolution", tr("Resolution", "Resolución"), {"1x", "2x", "3x", "4x"},
               deko ? std::clamp(s.scale, 1, 4) - 1 : 0,
               tr("How sharp the 3D is drawn inside, before it is fitted to your screen. Higher is sharper and slower.",
                  "Qué tan nítido se dibuja el 3D antes de ajustarlo a la pantalla. Más alto es más nítido y más lento."),
               {true, deko, deko, deko});
    if (!deko) r.reason = tr("Needs the GPU renderer.", "Requiere el renderizador GPU.");
    out.push_back(std::move(r));
    r = choice(kRowTextures, "graphics.textures", tr("3D textures", "Texturas 3D"),
               {tr("Pixels", "Píxeles"), tr("Smooth", "Suave"), tr("Sharp", "Nítido"), "xBR"},
               deko ? s.textures : 0,
               tr("How the 3D's textures are filtered when they are drawn larger.",
                  "Cómo se filtran las texturas 3D al dibujarlas más grandes."),
               {true, deko, deko, deko});
    if (!deko) r.reason = tr("Needs the GPU renderer.", "Requiere el renderizador GPU.");
    out.push_back(std::move(r));
#else
    // (Compute is for developers only, --renderer compute: a run on it shows the GPU renderer here; renderer_choice.hpp.)
    MenuRow r = choice(kRowRenderer, "graphics.renderer", tr("Renderer", "Renderizador"),
                       {"Software", renderer_choice::kGpuName}, s.gpu ? 1 : 0,
                       renderer_choice::kIsMetal
                           ? tr("Software draws the 3D as the DS does. Metal draws it on your Mac's GPU, and can draw it "
                                "larger and wider.",
                                "Software dibuja el 3D como la DS. Metal lo dibuja en la GPU de tu Mac y puede dibujarlo "
                                "más grande y ancho.")
                           : tr("Software draws the 3D as the DS does. OpenGL draws it on your graphics card, and can draw it "
                                "larger and wider.",
                                "Software dibuja el 3D como la DS. OpenGL lo dibuja en tu tarjeta gráfica y puede dibujarlo "
                                "más grande y ancho."),
                       {true, !s.gpu_failed});
    r.section = tr("RENDERER", "RENDERIZADOR");
    if (s.gpu_failed)
        r.help += tr(" The GPU renderer could not start here, so the game stays on Software.",
                     " El renderizador GPU no pudo iniciar aquí, así que el juego sigue en Software.");
    out.push_back(std::move(r));
    {
        int chosen = 0;
        for (int i = 0; i < 4; i++)
            if (s.gpu && kScales[i] == s.scale) chosen = i + 1;
        r = choice(kRowResolution, "graphics.resolution", tr("Resolution", "Resolución"),
                   {"1x", "2x", "4x", "6x", "8x"}, chosen,
                   tr("How sharp the 3D is drawn inside, before it is fitted to your window. 1x is the DS's own size (the "
                      "Software renderer). Higher is sharper and costs more of your graphics card.",
                      "Qué tan nítido se dibuja el 3D antes de ajustarlo a la ventana. 1x es el tamaño de la DS "
                      "(Software). Más alto es más nítido y exige más a tu gráfica."),
                   {!s.gpu, s.gpu, s.gpu, s.gpu, s.gpu});
        if (!s.gpu) r.reason = renderer_choice::kIsMetal
            ? tr("Needs the Metal renderer.", "Requiere el renderizador Metal.")
            : tr("Needs the OpenGL renderer.", "Requiere el renderizador OpenGL.");
        out.push_back(std::move(r));
    }
    {
        // (the GPU renderer's, the default: with Software, or a developer's Compute run, it is greyed and kept)
        const bool gl = s.gpu && !s.compute;
        r = choice(kRowTextures, "graphics.textures", tr("Texture filter", "Filtro de texturas"),
                   {tr("Off", "No"), tr("Smooth", "Suave"), "xBR 2x", "xBR 3x", "xBR 4x", "HQ2x", "HQ3x", "HQ4x"},
                   gl ? std::clamp(s.textures, 0, 7) : 0,
                   tr("How the 3D's textures are drawn larger: Smooth blends their texels; xBR and HQ redraw the pixel "
                      "art 2 to 4 times larger. More work for your graphics card.",
                      "Cómo se amplían las texturas 3D: Suave mezcla sus píxeles; xBR y HQ redibujan el pixel art "
                      "de 2 a 4 veces más grande. Exige más a tu gráfica."),
                   {true, gl, gl, gl, gl, gl, gl, gl});
        if (!gl) r.reason = renderer_choice::kIsMetal
            ? tr("Needs the Metal renderer.", "Requiere el renderizador Metal.")
            : tr("Needs the OpenGL renderer.", "Requiere el renderizador OpenGL.");
        if (!gl && s.textures)
            r.help += tr(" Saved: ", " Guardado: ") + std::string(r.choices[size_t(std::clamp(s.textures, 0, 7))]) +
                      tr(". Off is running now.", ". Ahora está desactivado.");
        out.push_back(std::move(r));
    }
    {
        const bool st = s.game == MenuGame::SpiritTracks;
        const int max_c = st ? 3 : 2;
        const int saved = (s.link_clothes >= 0 && s.link_clothes <= max_c) ? s.link_clothes : 0;
        const bool on = s.gpu && s.link_clothes_ok;
        std::vector<std::string> choices = {tr("Original", "Original"), tr("Red", "Rojo"), tr("Blue", "Azul")};
        std::vector<bool> en = {true, on, on};
        if (st) choices.push_back(tr("Purple", "Morado")), en.push_back(on);
        std::string help = st
            ? tr("Swap Link's clothes for a multiplayer colour without changing your save: on foot, on the train, on the maps and in the Collection. The engineer's uniform keeps its colours.",
                 "Cambia la ropa de Link por un color del multijugador sin modificar tu partida: a pie, en el tren, en los mapas y en la Colección. El uniforme de maquinista conserva sus colores.")
            : tr("Swap Link's clothes for a multiplayer colour without changing your save: on foot, on the ship and on the maps.",
                 "Cambia la ropa de Link por un color del multijugador sin modificar tu partida: a pie, en el barco y en los mapas.");
        r = choice(kRowLinkClothes, "graphics.link_clothes", tr("Link's clothes", "Ropa de Link"),
                   std::move(choices), on ? saved : 0, std::move(help), std::move(en));
        if (!s.link_clothes_ok)
            r.reason = tr("Costume textures were not found in this ROM.", "No se encontraron las texturas de traje en esta ROM.");
        else if (!s.gpu)
            r.reason = renderer_choice::kIsMetal
                ? tr("Needs the Metal renderer (Software has no texture cache).",
                     "Requiere el renderizador Metal (Software no tiene caché de texturas).")
                : tr("Needs the OpenGL or Compute renderer (Software has no texture cache).",
                     "Requiere el renderizador OpenGL o Compute (Software no tiene caché de texturas).");
        if (!on && saved)
            r.help += tr(" Saved: ", " Guardado: ") + std::string(r.choices[size_t(saved)]) +
                      tr(". Original is running now.", ". Ahora está en Original.");
        out.push_back(std::move(r));
    }
#endif
    r = choice(kRowFixes, "graphics.fixes", tr("3D fixes", "Correcciones 3D"),
               {tr("Off", "No"), tr("Seams", "Uniones"), tr("Warp", "Distorsión"), tr("Both", "Ambas")},
               s.gpu ? s.fixes : (s.fixes & 2),
               tr("Seams: fewer gaps between the 3D's polygons (GPU renderers). Warp: steadier textures on surfaces the "
                  "camera looks along.",
                  "Uniones: menos huecos entre los polígonos 3D (renderizadores GPU). Distorsión: texturas más "
                  "estables en superficies vistas de lado."),
               {true, s.gpu, true, s.gpu});
    r.section = "3D";
    out.push_back(std::move(r));
    r = choice(kRowFrameRate, "graphics.frame_rate", tr("3D frame rate", "Cuadros 3D"),
               {tr("Off", "No"), "60", "120", "144", "165", "240"},
               s.frame_rate > 0 ? std::clamp(s.frame_rate, 0, 5) : (s.interp ? 1 : 0),
               tr("Smoother 3D motion: each new 3D scene is blended with the one before, so the game's 30 fps 3D moves "
                  "faster. Off: as the game draws it. One frame more lag, and more work.",
                  "Movimiento 3D más fluido: cada escena 3D se mezcla con la anterior para superar los 30 fps del "
                  "juego. No: como lo dibuja el juego. Añade un cuadro de latencia y más carga."));
    out.push_back(std::move(r));
#if !defined(__SWITCH__)
    r = toggle(kRowVsync, "graphics.vsync", "VSync", s.vsync,
               tr("Each picture waits for the monitor, so none is torn. Adds a little lag. Off: shown at once. Does "
                  "nothing on a monitor slower than 60 Hz or while fast-forwarding.",
                  "Cada imagen espera al monitor, así no se ve cortada. Añade algo de latencia. No: se muestra al "
                  "momento. Sin efecto en monitores de menos de 60 Hz o en avance rápido."));
    r.badge = "PC";
    out.push_back(std::move(r));
#endif
    r = choice(kRowSmoothCuts, "graphics.smooth_cuts", "Camera cuts", {"Cut", "Smooth"}, s.smooth_cuts ? 1 : 0,
               "Smooth: a camera cut within the same place becomes a short camera move instead of cutting. Cut: as "
               "the game draws it.");
    out.push_back(std::move(r));
#ifdef __SWITCH__
    r = choice(kRowWide, "graphics.wide", tr("Widescreen", "Pantalla ancha"), {"4:3"}, 0,
               tr("The DS's own shape.", "La proporción propia de la DS."));
    r.section = "SHAPE";
    r.reason = tr("Not on Switch yet.", "Aún no en Switch.");
    out.push_back(std::move(r));
#else
    {
        int chosen = 0;
        for (int i = 1; i < 4; i++)
            if (s.wide && s.gpu && kWideModes[i] == s.wide_mode) chosen = i;
        r = choice(kRowWide, "graphics.wide", tr("Widescreen", "Pantalla ancha"),
                   {"4:3", "16:10", "16:9", "21:9"}, chosen,
                   tr("Shows more of the world at the sides, to fill a wide window. The HUD stays at the edges.",
                      "Muestra más del mundo a los lados para llenar una ventana ancha. El HUD queda en los bordes."),
                   {true, s.gpu, s.gpu, s.gpu});
        r.section = "SHAPE";
        if (!s.gpu) r.reason = renderer_choice::kIsMetal
            ? tr("Needs the Metal renderer.", "Requiere el renderizador Metal.")
            : tr("Needs the OpenGL renderer.", "Requiere el renderizador OpenGL.");
        out.push_back(std::move(r));
    }
#endif
    {
        r = choice(kRowCinemaBars, "graphics.cinema_bars", "Cinema bars", {"Off", "Cutscenes", "Always"},
                   s.gpu ? std::clamp(s.cinema_bars, 0, 2) : 0,
                   "Black bars above and below the 3D picture (down to 2.39:1), behind dialogue text and the HUD.",
                   {true, s.gpu, s.gpu});
        r.section = "CINEMA";
        if (!s.gpu) r.reason = "Needs a GPU renderer.";
        out.push_back(std::move(r));
        const bool dof_ok = s.gpu && !s.compute;
        const char* const gpu_reason = renderer_choice::kIsMetal
            ? "Needs the Metal renderer." : "Needs the OpenGL renderer.";
        r = choice(kRowCinemaDof, "graphics.cinema_dof", "Depth of field", {"Off", "Cutscenes", "Always"},
                   dof_ok ? std::clamp(s.cinema_dof, 0, 2) : 0,
                   "Blurs the 3D scene away from the middle of the picture, leaving dialogue text and the HUD sharp.",
                   {true, dof_ok, dof_ok});
        if (!dof_ok) r.reason = gpu_reason;
        out.push_back(std::move(r));
        r = toggle(kRowRtLight, "graphics.rt_light", "Real-time lighting", dof_ok && s.rt_light,
                   "Sun shadows and light from flames and magic on the 3D scene, leaving dialogue text and the HUD untouched.");
        r.section = "LIGHTING";
        r.badge = "BETA";
        if (!dof_ok) r.reason = gpu_reason;
        out.push_back(std::move(r));
        r = choice(kRowContactShadows, "graphics.contact_shadows", "Contact shadows", {"Off", "Soft", "Strong"},
                   dof_ok ? std::clamp(s.contact_shadows, 0, 2) : 0,
                   "Soft darkening in corners and under characters, pots and bushes on the 3D scene.",
                   {true, dof_ok, dof_ok});
        r.badge = "BETA";
        if (!dof_ok) r.reason = gpu_reason;
        out.push_back(std::move(r));
        r = choice(kRowGlow, "graphics.glow", "Glow", {"Off", "Soft", "Strong"},
                   dof_ok ? std::clamp(s.glow, 0, 2) : 0,
                   "Soft bloom around flames, lava, lamps, warp pads, bright windows and the sun on the sea.",
                   {true, dof_ok, dof_ok});
        r.badge = "BETA";
        if (!dof_ok) r.reason = gpu_reason;
        out.push_back(std::move(r));
    }
    {
        static const std::vector<std::string> kPercentSteps = {"0%",  "10%", "20%", "30%", "40%", "50%",
                                                               "60%", "70%", "80%", "90%", "100%"};
        std::vector<std::string> filters;
        filters.reserve(kScreenFilterCount);
        for (int i = 0; i < kScreenFilterCount; i++) filters.emplace_back(screen_filter_name(ScreenFilter(i)));
        const ScreenFilter sf = ScreenFilter(std::clamp(s.screen_filter, 0, kScreenFilterCount - 1));
        r = choice(kRowScreenFilter, "graphics.screen_filter", tr("Screen filter", "Filtro de pantalla"),
                   std::move(filters), int(sf), screen_filter_help(sf));
        r.section = tr("SCREEN FILTER", "FILTRO DE PANTALLA");
        out.push_back(std::move(r));

        const bool has_str = screen_filter_has_strength(sf);
        r = choice(kRowFilterStrength, "graphics.filter_strength", tr("Filter strength", "Intensidad del filtro"),
                   kPercentSteps, has_str ? std::clamp((s.filter_strength + 5) / 10, 0, 10) : 0,
                   tr("How strong the screen filter effect is (0% turns the effect off).",
                      "Qué tan fuerte es el efecto del filtro de pantalla (0% lo desactiva)."));
        if (!has_str) {
            r.reason = sf == ScreenFilter::None
                           ? tr("Pick a screen filter other than None first.",
                                "Elige primero un filtro distinto de Ninguno.")
                           : tr("Sharp pixels has no strength adjustment.",
                                "Píxeles nítidos no tiene ajuste de intensidad.");
        }
        out.push_back(std::move(r));

        const Upscaler up = Upscaler(std::clamp(s.upscaler, 0, kUpscalerCount - 1));
        const bool blocked_by_filter = sf != ScreenFilter::None;
        std::vector<std::string> upscalers;
        upscalers.reserve(kUpscalerCount);
        for (int i = 0; i < kUpscalerCount; i++) upscalers.emplace_back(upscaler_name(Upscaler(i)));
        r = choice(kRowUpscaler, "graphics.upscaler", tr("Upscaler", "Escalador"),
                   std::move(upscalers), int(up), upscaler_help(up, blocked_by_filter));
        r.section = tr("UPSCALER", "ESCALADOR");
        out.push_back(std::move(r));

        const bool up_active = up != Upscaler::Off && !blocked_by_filter;
        r = choice(kRowUpscalerSharpness, "graphics.upscaler_sharpness", tr("Sharpness", "Nitidez"),
                   kPercentSteps, std::clamp((clamp_upscaler_sharpness(s.upscaler_sharpness) + 5) / 10, 0, 10),
                   tr("How strong upscaler sharpening is (0% is minimum; default 50%).",
                      "Qué tan fuerte es la nitidez del escalador (0% es el mínimo; por defecto 50%)."));
        if (!up_active) {
            r.reason = blocked_by_filter
                           ? tr("Paused while a Screen filter is active.",
                                "En pausa mientras haya un filtro de pantalla activo.")
                           : tr("Turn on Upscaler first.",
                                "Activa primero el Escalador.");
        }
        out.push_back(std::move(r));
    }
    if (s.game == MenuGame::SpiritTracks) {
        r = choice(kRowLinkOutfit, "graphics.link_outfit", tr("Link's outfit", "Traje de Link"),
                   {tr("As in the story", "Según la historia"),
                    tr("Green clothes", "Ropa verde"),
                    tr("Engineer's uniform", "Uniforme de maquinista")},
                   s.link_outfit_ok ? std::clamp(s.link_outfit, 0, 2) : 0,
                   tr("Choose what Link wears without changing your save. On the train and in dungeons, it shows in the next area.",
                      "Elige qué lleva Link sin cambiar tu partida. En el tren y en las mazmorras se ve en la siguiente zona."));
        r.section = tr("OUTFIT", "TRAJE");
        if (!s.link_outfit_ok) {
            r.enabled = {true, false, false};
            r.reason = tr("Not available for this ROM release yet.",
                          "Aún no disponible para esta edición de la ROM.");
        }
        out.push_back(std::move(r));
    }
}

// The Audio tab: everything about sound.
void audio_rows(const MenuState& s, std::vector<MenuRow>& out) {
    const bool ph = s.game == MenuGame::PhantomHourglass;
    MenuRow vol = slider(kRowMasterVolume, "game.master_volume", tr("Master volume", "Volumen general"),
                         s.master_volume,
                         tr("Overall game audio level (0% mutes sound; 100% is the DS's own level).",
                            "Nivel general del audio del juego (0% silencia el sonido; 100% es el nivel de la DS)."));
    vol.section = tr("VOLUME", "VOLUMEN");
    out.push_back(std::move(vol));
    const auto level = [&](int id, const char* key, std::string label, int percent, std::string help) {
        out.push_back(slider(id, key, std::move(label), percent, std::move(help)));
    };
    level(kRowMusicVolume, "game.music_volume", tr("Music volume", "Volumen de la música"), s.music_volume,
          tr("The songs only. Under Master volume; 100% is the game's own level.",
             "Solo las canciones. Bajo el volumen general; 100% es el nivel del juego."));
    level(kRowSfxVolume, "game.sfx_volume", tr("Sound effects volume", "Volumen de los efectos"), s.sfx_volume,
          ph ? tr("Everything that is not a song: effects, voices, menus, wind and sea, and the short tunes when you "
                  "find or solve something.",
                  "Todo lo que no es una canción: efectos, voces, menús, viento y mar, y las melodías cortas al "
                  "encontrar o resolver algo.")
             : tr("Everything that is not a song: effects, voices, menus, the train, the Spirit Flute with its duets, "
                  "and the short tunes when you find or solve something.",
                  "Todo lo que no es una canción: efectos, voces, menús, el tren, la flauta con sus dúos, y las "
                  "melodías cortas al encontrar o resolver algo."));
    level(kRowBeepVolume, "game.beep_volume", tr("Low health beep volume", "Volumen del aviso de vida"), s.beep_volume,
          tr("The beep while you have few hearts left. Sound effects volume does not change it.",
             "El pitido cuando te quedan pocos corazones. El volumen de los efectos no lo cambia."));
    out.push_back(toggle(kRowMuteBackground, "game.mute_background",
                         tr("Mute in the background", "Silenciar en segundo plano"), s.mute_background,
                         tr("No sound while you use another program.", "Sin sonido mientras usas otro programa.")));
    {
        const int mode = std::clamp(s.audio_mode, 0, 4);
        MenuRow out_mode = choice(kRowAudioMode, "game.audio_mode", tr("Sound output", "Salida de sonido"),
                                  {tr("Standard", "Estándar"), tr("Stereo", "Estéreo"), tr("Headphones", "Auriculares"), "5.1", "7.1"},
                                  mode,
                                  tr("The game's own music and sounds, mixed cleaner than the DS could. Pick what you listen "
                                     "on; 5.1 and 7.1 need that many speakers, else stereo plays. Standard is the DS's own sound.",
                                     "La música y los sonidos del juego, mezclados con más limpieza que en la DS. Elige con "
                                     "qué escuchas; 5.1 y 7.1 necesitan esos altavoces, si no suena en estéreo. Estándar es "
                                     "el sonido propio de la DS."));
        out_mode.section = tr("MUSIC", "MÚSICA");
        out.push_back(std::move(out_mode));
        MenuRow quality = choice(kRowAudioQuality, "game.audio_quality", tr("Audio quality", "Calidad de audio"),
                                 {"48 kHz", "96 kHz"}, std::clamp(s.audio_quality, 0, 1),
                                 tr("How finely that sound is mixed. 96 kHz takes more processor time, and most "
                                    "people hear no difference.",
                                    "Con qué detalle se mezcla ese sonido. 96 kHz usa más procesador, y casi "
                                    "nadie nota la diferencia."));
        if (mode == 0) quality.reason = tr("Pick another Sound output first.", "Primero elige otra Salida de sonido.");
        out.push_back(std::move(quality));
        std::string music = tr("Enhanced plays the game's songs with more instruments and a larger hall. They are made on this "
                               "device from your own game, in a few minutes while you play. My files plays yours from the "
                               "my-music folder, each named after its song's number.",
                               "Mejorada toca las canciones del juego con más instrumentos y una sala más grande. Se crean "
                               "en este aparato a partir de tu propio juego, en unos minutos mientras juegas. Mis archivos "
                               "pone los tuyos de la carpeta my-music, cada uno con el número de su canción.");
        if (s.music == 1 && s.music_made < s.music_all)
            music = tr("Ready so far: ", "Listas por ahora: ") + std::to_string(s.music_made) + tr(" of ", " de ") +
                    std::to_string(s.music_all) + ". " + music;
        out.push_back(choice(kRowMusic, "game.music", tr("Music", "Música"),
                             {tr("Original", "Original"), tr("Enhanced", "Mejorada"), tr("My files", "Mis archivos")},
                             std::clamp(s.music, 0, 2), music));
    }
    out.push_back(action(kRowAudioReset, "game.audio_reset", tr("Restore audio defaults", "Restablecer el audio"),
                         tr("Restore", "Restablecer"),
                         tr("The four volumes back to 100%, and sound in the background.",
                            "Los cuatro volúmenes al 100%, y sonido en segundo plano.")));
}

void controls_rows(const MenuState& s, std::vector<MenuRow>& out, int capture) {
    const bool ph = s.game == MenuGame::PhantomHourglass;
    MenuRow r = choice(kRowPadMode, "controls.mode", tr("Input mode", "Modo de entrada"),
                       {tr("Auto", "Auto"), tr("Controller", "Mando"), tr("Touch", "Táctil")}, s.pad_mode,
                       tr("Auto is right for keyboard, controller and touch. Controller: the pointer without a controller, too. Touch turns "
                          "off the pointer, item aiming, and playing choices, shops, menu bars and blocks with buttons.",
                          "Auto sirve para teclado, mando y táctil. Mando: el puntero también sin mando. Táctil desactiva el "
                          "puntero, apuntar objetos y usar con botones las respuestas, tiendas, barras de menú y bloques."));
    r.section = tr("INPUT", "ENTRADA");
    out.push_back(std::move(r));
    r = toggle(kRowPadPlay, "controls.pad_play", tr("Button actions", "Acciones con botones"),
               s.pad_play && !s.rom_patched,
               ph ? tr("Link's sword, roll and talk on the buttons: A acts, B swings, Y and B spins, A and a way rolls. "
                       "Select and the D-pad open the game's menus.",
                       "La espada, rodar y hablar con botones: A actúa, B ataca, Y y B dan ataque giratorio, A y dirección "
                       "ruedan. Select y la cruceta abren los menús del juego.")
                  : tr("Link's sword, roll and talk on the buttons: A acts, B swings, X spins, A and a way rolls. On the game's "
                       "screens a pointer: the stick or D-pad moves it, A taps, B goes back.",
                       "La espada, rodar y hablar con botones: A actúa, B ataca, X da el ataque giratorio, A y dirección ruedan. "
                       "En las pantallas del juego, un puntero: la palanca o cruceta lo mueve, A toca, B vuelve atrás."));
    if (s.rom_patched)
        r.reason = tr("Your patched ROM has its own controls.", "Tu ROM parcheada tiene sus propios controles.");
    out.push_back(std::move(r));
    // (Spirit Tracks: LT is Phantom Zelda's key while she is there)
    r = toggle(kRowLockOn, "controls.lock_on", tr("Lock-on", "Fijar objetivo"), s.lock_on && s.pad_play,
               ph ? tr("LT held: Link faces the nearest enemy and walks round it. LT again: the next one. For a "
                       "controller, with Button actions on. LT set as a DS button stays that button.",
                       "LT mantenido: Link mira al enemigo más cercano y camina a su alrededor. LT otra vez: el "
                       "siguiente. Para un mando, con Acciones con botones. LT asignado a un botón de la DS sigue "
                       "siendo ese botón.")
                  : tr("LT held: Link faces the nearest enemy and walks round it. LT again: the next one. For a "
                       "controller, with Button actions on. While Zelda is with him, LT is hers.",
                       "LT mantenido: Link mira al enemigo más cercano y camina a su alrededor. LT otra vez: el "
                       "siguiente. Para un mando, con Acciones con botones. Mientras Zelda está con él, LT es de ella."));
    if (!s.pad_play) r.reason = tr("Turn Button actions on first.", "Activa primero Acciones con botones.");
    out.push_back(std::move(r));
    out.push_back(choice(kRowStick, "controls.stick", tr("Left stick", "Palanca izquierda"),
                         {tr("D-pad", "Cruceta"), tr("Analog", "Analógico")}, s.stick ? 1 : 0,
                         tr("Analog: the left stick moves Link at its own speed, as the stylus does. D-pad: the stick is "
                            "the D-pad.",
                            "Analógico: la palanca izquierda mueve a Link a su propia velocidad, como el lápiz. Cruceta: "
                            "la palanca actúa como la cruceta.")));
    out.push_back(choice(kRowPointerSpeed, "controls.pointer_speed", tr("Pointer speed", "Velocidad del puntero"),
                         {tr("Slow", "Lenta"), tr("Normal", "Normal"), tr("Fast", "Rápida")},
                         s.pointer_speed,
                         tr("How fast the right stick and the D-pad move the controller's pointer.",
                            "Qué tan rápido mueven el puntero la palanca derecha y la cruceta.")));
    out.push_back(choice(kRowVirtualStylus, "controls.virtual_stylus", tr("Virtual stylus", "Lápiz virtual"),
                         {tr("Off", "No"), tr("Fallback", "Alternativa"), tr("Always", "Siempre")},
                         std::clamp(s.virtual_stylus, 0, 2),
                         tr("When a controller brings up its pointer on the touch screen. Fallback: only where the buttons "
                            "cannot do it, such as maps and puzzles. Always: also with the right stick, anywhere. Off: "
                            "never. Touch and mouse stay the stylus.",
                            "Cuándo muestra el control su puntero en la pantalla táctil. Alternativa: solo donde los botones "
                            "no bastan, como mapas y acertijos. Siempre: también con la palanca derecha, en cualquier parte. "
                            "No: nunca. El dedo y el ratón siguen siendo el lápiz.")));
    out.push_back(toggle(kRowChoiceSelect, "controls.choice_select", tr("Choices with D-pad", "Opciones con cruceta"),
                         s.choice_select,
                         tr("In a conversation, pick the answer with the D-pad or the stick and A, instead of tapping it.",
                            "En una conversación, elige la respuesta con la cruceta o palanca y A, en vez de tocarla.")));
    out.push_back(toggle(kRowStartHold, "controls.start_hold", tr("Hold Start for menu", "Mantener Start para el menú"),
                         s.start_hold,
                         tr("Holding Start for 1.5 seconds opens this menu; a short press is Start as ever.",
                            "Mantener Start 1.5 segundos abre este menú; una pulsación corta es Start, como siempre.")));
#ifndef __ANDROID__
    {
        MenuRow m = choice(kRowMouse, "controls.mouse", tr("Mouse edge", "Borde del ratón"),
                           {tr("Free", "Libre"), tr("While drawing", "Al dibujar"), tr("Always", "Siempre")},
                           std::clamp(s.mouse, 0, 2),
                           tr("Whether the mouse is held on the touch screen: never, while drawing on it, or all the time. "
                              "Free, a drag past the edge still goes on touching at the edge.",
                              "Si el ratón se queda en la pantalla táctil: nunca, al dibujar o siempre. En Libre, arrastrar "
                              "más allá del borde sigue tocando en el borde."));
        m.badge = "PC";
        out.push_back(std::move(m));
        m = choice(kRowMouseCursor, "controls.mouse_cursor", tr("Mouse cursor", "Cursor del ratón"),
                   {tr("Show", "Mostrar"), tr("Hide while playing", "Ocultar al jugar")}, std::clamp(s.mouse_cursor, 0, 1),
                   tr("Hide while playing: no cursor on foot, on the ship or train and while aiming (for a gyro used as a "
                      "mouse). It stays in menus, maps, talks and wherever you must point; a left click brings it back "
                      "for 3 seconds.",
                      "Ocultar al jugar: sin cursor a pie, en el barco o el tren y al apuntar (para un giroscopio que hace "
                      "de ratón). Sigue en menús, mapas, diálogos y donde haya que señalar; un clic izquierdo lo "
                      "devuelve 3 segundos."));
        m.badge = "PC";
        out.push_back(std::move(m));
    }
#endif
    // (the adventure menu and the free camera, ph_*.hpp and st_*.hpp: not on Spirit Tracks' Europe release)
    const bool usa_only = s.europe && !ph;
    r = toggle(kRowAdventureMenu, "controls.adventure_menu", tr("Adventure menu", "Menú de aventura"),
               s.adventure_menu && !usa_only,
               tr("The Menu button, Start, Select, V or a controller's D-pad Left held a moment (Up on the ship or train) open one menu with tabs: items, collection, map, "
                  "chart/rail map, fast travel and save.",
                  "El botón Menu, Start, Select, V o mantener Izquierda en la cruceta (Arriba en el barco o el tren) abren un menú con pestañas: objetos, colección, mapa, carta náutica o mapa de vías, viaje rápido y guardado."));
    if (usa_only) r.reason = tr("USA release only: off on this Europe ROM.",
                                "Solo edición EE. UU.: apagado en esta ROM europea.");
    out.push_back(std::move(r));
    r = toggle(kRowFreeCam, "controls.free_camera", tr("Free camera", "Cámara libre"), s.free_cam && !usa_only,
               tr("On foot, the right stick turns the camera around Link (a little in temples).",
                  "A pie, la palanca derecha gira la cámara alrededor de Link (un poco en los templos)."));
    if (usa_only) r.reason = tr("USA release only: off on this Europe ROM.",
                                "Solo edición EE. UU.: apagado en esta ROM europea.");
    out.push_back(std::move(r));
    if (ph) {
        out.push_back(toggle(kRowRumble, "controls.rumble", tr("Rumble", "Vibración"), s.rumble,
                             tr("The controller rumbles when Link is hurt.",
                                "El mando vibra cuando Link recibe daño.")));
    }
    r = choice(kRowAimMode, "controls.aim_mode", tr("Item aiming", "Apuntado de objetos"),
               {tr("Item-aware", "Según objeto"), tr("Classic pointer", "Puntero clásico"), tr("Targets", "Objetivos"), tr("One button", "Un botón")},
               s.aim_mode,
               tr("Item-aware: an item held ready aims its own way (the stick draws the boomerang's path, moves the "
                  "bow's reticle). Classic: the pointer, as before. Targets: highlights valid targets in reach; flick "
                  "the stick to switch, hold to free aim. One button: L or R alone. A tap uses the item at the target in front; "
                  "held, a stick picks the target, letting go uses it, B goes back.",
                  "Según objeto: cada objeto apunta a su manera (la palanca traza el bumerán o mueve la mira del "
                  "arco). Puntero clásico: el puntero de siempre. Objetivos: marca los objetivos válidos al alcance; "
                  "un toque de palanca cambia, mantener apunta libremente. Un botón: solo L o R. Un toque usa el objeto en el "
                  "objetivo de delante; mantenido, la palanca elige, soltar lo usa y B vuelve atrás."));
    r.section = tr("ITEMS", "OBJETOS");
    out.push_back(std::move(r));
    out.push_back(choice(kRowAimSpeed, "controls.aim_speed", tr("Aim speed", "Velocidad de apuntado"),
                         {"1", "2", "3", "4", "5"}, s.aim_speed,
                         tr("How fast the stick draws a path or moves the reticle while aiming an item.",
                            "Qué tan rápido traza una ruta o mueve la mira la palanca al apuntar.")));
    // (the same setting as Accessibility's row, here too beside the aiming it goes with)
    out.push_back(choice(kRowItemReady, "controls.item_ready", tr("Item ready (L / R)", "Objeto listo (L / R)"),
                         {tr("Hold", "Mantener"), tr("Toggle", "Alternar")}, s.item_hold,
                         tr("Toggle: a press of L or R readies the item and the next puts it away, so nothing is held while you "
                            "aim. Also under Accessibility.",
                            "Alternar: un toque de L o R prepara el objeto y el siguiente lo guarda; no hay que mantener nada al "
                            "apuntar. También en Accesibilidad.")));
    if (ph)
        out.push_back(choice(kRowBombchuMode, "controls.bombchu_mode", tr("Bombchu", "Bombchu"),
                             {tr("Draw a route", "Dibujar ruta"), tr("Drive it", "Conducirlo")}, s.bombchu_mode,
                             tr("Draw a route: its map comes up, as in the original. Drive it: with L or R held, RT or A sends "
                                "it off, the left stick steers it, and RT or A explodes it. With One button, L or R does both.",
                                "Dibujar ruta: sale su mapa, como en el original. Conducirlo: con L o R pulsado, RT o A lo "
                                "lanza, la palanca izquierda lo guía y RT o A lo hace explotar. Con Un botón, L o R hace ambas cosas.")));
    out.push_back(toggle(kRowCannonAssist, "controls.cannon_assist", tr("Cannon aim assist", "Ayuda de puntería del cañón"),
                         s.cannon_assist,
                         ph ? tr("At sea, the stick's crosshair slows over an enemy, settles on it and follows it, and the shot goes to it. USA release.",
                                 "En el mar, la mira de la palanca frena sobre un enemigo, se fija en él y lo sigue, y el disparo va hacia él. Edición EE. UU.")
                            : tr("On the train, the stick's crosshair slows over an enemy or a rabbit, settles on it and follows it, and the shot goes to it.",
                                 "En el tren, la mira de la palanca frena sobre un enemigo o un conejo, se fija en él y lo sigue, y el disparo va hacia él.")));
    out.push_back(toggle(kRowQuickCycle, "controls.quick_cycle", tr("D-pad quick-cycle", "Cambio rápido con cruceta"),
                         s.quick_cycle,
                         tr("On foot, a tap on D-pad Left or Right takes the item before or after. Holding Right (F on a keyboard) opens the item wheel.",
                            "A pie, un toque a Izquierda o Derecha en la cruceta cambia de objeto. Mantener Derecha (F en un teclado) abre la rueda de objetos.")));
    out.push_back(choice(kRowWheelCycle, "controls.wheel_cycle", tr("Mouse wheel picks items", "La rueda del ratón cambia objetos"),
                         {tr("Off", "No"), tr("On", "Sí"), tr("Reversed", "Invertida")}, s.wheel_cycle,
                         tr("On foot, scroll the mouse wheel to take the next or previous item. Reversed flips the direction. Does not affect menus or resizing the minimap.",
                            "A pie, gira la rueda del ratón para elegir el objeto siguiente o anterior. Invertida cambia el sentido. No afecta a los menús ni al minimapa.")));
    r = choice(kRowPadLayout, "controls.pad_layout", tr("Gamepad layout", "Disposición del mando"),
               {"Nintendo", "Xbox", tr("Custom", "Personalizado")},
               int(pad_layout(s.buttons)),
               tr("Nintendo puts the DS's A on the right face button, as on a Nintendo pad; Xbox puts it on the bottom "
                  "one. Custom: your own, from Gamepad buttons.",
                  "Nintendo pone el botón A de la DS a la derecha, como en un mando Nintendo; Xbox lo pone abajo. "
                  "Personalizado: el tuyo, desde Botones del mando."),
               {true, true, false});
    r.section = tr("BUTTONS", "BOTONES");
    out.push_back(std::move(r));
    r = MenuRow{};
    r.id = kRowPadPage, r.key = "controls.pad_page", r.label = tr("Gamepad buttons", "Botones del mando"),
    r.kind = RowKind::Page, r.verb = tr("Open", "Abrir"), r.choices = {tr("Open", "Abrir")}, r.enabled = {true};
    r.help = tr("Change which gamepad button is each DS button. A button already in use swaps places. This menu follows "
                "your map too. The train's or ship's own buttons: the launcher's Controller Mapping.",
                "Cambia qué botón del mando corresponde a cada botón de la DS. Si ya está en uso, intercambia su lugar. "
                "Este menú también sigue tu mapa. Los del tren o barco: Controller Mapping del lanzador.");
    out.push_back(std::move(r));
#ifndef __SWITCH__
    r = choice(kRowKeyLayout, "controls.key_layout", tr("Keyboard layout", "Disposición del teclado"),
               {tr("Default", "Predeterminado"), "WASD", tr("Custom", "Personalizado")},
               int(key_layout(s.buttons)),
               tr("Default: arrows move, X is A, Z is B. WASD: the letters move. Custom: your own, from Keyboard keys.",
                  "Predeterminado: flechas mueven, X es A, Z es B. WASD: las letras mueven. Personalizado: el tuyo, "
                  "desde Teclas del teclado."),
               {true, true, false});
    r.badge = "PC";
    out.push_back(std::move(r));
    r = MenuRow{};
    r.id = kRowKeyPage, r.key = "controls.key_page", r.label = tr("Keyboard keys", "Teclas del teclado"),
    r.kind = RowKind::Page, r.verb = tr("Open", "Abrir"), r.choices = {tr("Open", "Abrir")}, r.enabled = {true},
    r.badge = "PC";
    r.help = tr("Change which key is each DS button, the microphone's blow and the lid. A key already in use swaps places.",
                "Cambia qué tecla corresponde a cada botón de la DS, al micrófono y a la tapa. Si ya está en uso, intercambia su lugar.");
    out.push_back(std::move(r));
#endif
    r = action(kRowBindReset, "controls.reset", tr("Reset all buttons and keys", "Restablecer botones y teclas"),
               tr("Reset", "Restablecer"),
               tr("Puts every gamepad button and key back as it was at first, the train's or ship's too.",
                  "Devuelve todos los botones del mando y teclas a su valor inicial, también los del tren o barco."),
               Applies::AtOnce);
    r.kept = Kept::Settings;
    r.danger = true;
    r.confirm = tr("Reset every gamepad button and key, the train's or ship's too?",
                   "¿Restablecer todos los botones del mando y teclas, también los del tren o barco?");
    r.confirm_verb = tr("Reset", "Restablecer");
    out.push_back(std::move(r));
    (void)capture;
}

void pad_page_rows(const MenuState& s, std::vector<MenuRow>& out, int capture) {
    for (int ds = 0; ds < kPadSlots; ds++) {
        const bool port = ds >= kDsButtons;  // (the port's own: the screen swap, the blow and the optional ones)
        MenuRow r;
        r.id = kRowPadBind0 + ds;
        r.key = kPadBindKeys[ds];
        r.label = !port                ? std::string("DS ") + kDsButtonNames[ds]
                  : ds == int(kSlotSwap) ? tr("Swap screens", "Cambiar pantallas")
                  : ds == int(kSlotBlow) ? tr("Blow (microphone)", "Soplar (micrófono)")
                  : ds == int(kSlotCursor) ? tr("Show / hide mouse cursor", "Mostrar / ocultar cursor")
                  : ds == int(kSlotSave)   ? tr("Save state", "Guardar estado")
                  : ds == int(kSlotLoad)   ? tr("Load state (hold)", "Cargar estado (mantener)")
                  : ds == int(kSlotLid)    ? tr("Close the lid", "Cerrar la tapa")
                  : ds == int(kSlotCenter) ? tr("Recenter mouse", "Centrar el ratón")
                                           : tr("Shout (microphone)", "Gritar (micrófono)");
        r.kind = RowKind::Capture;
        r.value = capture >= 0 && capture == pad_capture(ds) ? tr("Press a button...", "Pulsa un botón...")
                                : binding_text(s.buttons, ds, false, s.pad_face);
        r.verb = tr("Change", "Cambiar");
        r.choices = {tr("Change", "Cambiar")};
        r.enabled = {true};
        r.help = tr("Press A, then the gamepad button (or key) for the DS's ",
                    "Pulsa A y luego el botón del mando (o tecla) para el botón ") +
                 std::string(kPadSlotNames[ds]) +
                 tr(". Esc, or the button it has now, leaves it as it was. The Guide button is kept for this menu.",
                    " de la DS. Esc, o el botón que ya tiene, lo deja como estaba. El botón Guía se reserva para este menú.");
        if (port)
            r.help = tr("Press A, then the gamepad button that ", "Pulsa A y luego el botón del mando que ") +
                     (ds == int(kSlotSwap) ? tr("swaps the screen shown; held, it shows or hides the minimap", "cambia la pantalla que se ve; mantenido, muestra u oculta el minimapa")
                                      : tr("blows into the microphone; with the Swap screens button, a shout", "sopla al micrófono; con el de Cambiar pantallas, un grito")) +
                     tr(". Not LT or RT. One already in use swaps places. Esc cancels.", ". No LT ni RT. Si ya está en uso, intercambia su lugar. Esc cancela.");
        if (ds == int(kSlotCursor)) {
            r.badge = "PC";
            r.help = tr("Press A, then the button (a back paddle too) that hides the mouse cursor while playing, or brings "
                        "it back: the Mouse cursor setting. Not A, B, Start, the D-pad, LT or RT. A button in use is taken "
                        "from what had it; its own again: none. B or Esc cancels.",
                        "Pulsa A y luego el botón (o paleta trasera) que oculta el cursor del ratón al jugar o lo devuelve: "
                        "el ajuste Cursor del ratón. No A, B, Start, la cruceta, LT ni RT. Si está en uso, se le quita a lo "
                        "que lo tenía; el mismo otra vez: ninguno. B o Esc cancela.");
        }
        if (ds > int(kSlotCursor)) {
            r.badge = "PC";
            r.help = (ds == int(kSlotSave)   ? tr("Saves a state to the slot chosen on Save States, over what is there, as F5.",
                                                  "Guarda un estado en la ranura elegida en Estados, sobre lo que haya, como F5.")
                      : ds == int(kSlotLoad) ? tr("Held for half a second, loads the slot chosen on Save States, as F8. What you did since is lost.",
                                                  "Mantenido medio segundo, carga la ranura elegida en Estados, como F8. Se pierde lo hecho desde entonces.")
                      : ds == int(kSlotLid)  ? tr("A tap closes the DS and opens it again; held, it stays closed (the game's lid puzzles).",
                                                  "Un toque cierra la DS y la abre; mantenido, sigue cerrada (acertijos de la tapa).")
                      : ds == int(kSlotCenter) ? tr("Puts the mouse pointer back in the middle of the screen: for a gyro used as a mouse.",
                                                    "Devuelve el puntero del ratón al centro de la pantalla: para un giroscopio usado como ratón.")
                                             : tr("Shouts into the microphone while held. Swap screens and Blow together still do too.",
                                                  "Grita al micrófono mientras se mantiene. Cambiar pantallas y Soplar juntos también.")) +
                     tr(" Not A, B, Start, the D-pad, LT or RT. A button in use is taken from what had it; its own again: "
                        "none. B or Esc cancels.",
                        " No A, B, Start, la cruceta, LT ni RT. Si está en uso, se le quita a lo que lo tenía; el mismo otra "
                        "vez: ninguno. B o Esc cancela.");
        }
        if (ds == int(kSlotSwap)) r.section = tr("SCREENS AND MICROPHONE", "PANTALLAS Y MICRÓFONO");
        if (ds == 0) r.section = tr("DS BUTTONS ON YOUR GAMEPAD", "BOTONES DE LA DS EN TU MANDO");
        out.push_back(std::move(r));
    }
    // (no reset here: the pad page's own "Reset all buttons and keys" also reset the keys, which surprised;
    // the Controls main page keeps the one reset, and the Keyboard keys page its own)
}

void key_page_rows(const MenuState& s, std::vector<MenuRow>& out, int capture) {
    for (int ds = 0; ds < kDsButtons; ds++) {
        MenuRow r;
        r.id = kRowKeyBind0 + ds;
        r.key = kKeyBindKeys[ds];
        r.label = std::string("DS ") + kDsButtonNames[ds];
        r.kind = RowKind::Capture;
        r.value = capture == ds ? tr("Press a key...", "Pulsa una tecla...")
                                : binding_text(s.buttons, ds, true, s.pad_face);
        r.verb = tr("Change", "Cambiar");
        r.choices = {tr("Change", "Cambiar")};
        r.enabled = {true};
        r.help = tr("Press Enter, then the key for the DS's ", "Pulsa Enter y luego la tecla para el botón ") +
                 std::string(kDsButtonNames[ds]) + tr(". Esc cancels.", " de la DS. Esc cancela.");
        if (ds == 0) r.section = tr("DS BUTTONS ON YOUR KEYBOARD", "BOTONES DE LA DS EN TU TECLADO");
        out.push_back(std::move(r));
    }
    const int extras = s.game == MenuGame::SpiritTracks ? 3 : 2;  // (Spirit Tracks: the Zelda key, st_zelda.hpp)
    for (int extra = 0; extra < extras; extra++) {
        MenuRow r;
        r.kind = RowKind::Capture;
        const int me = kDsButtons + extra;
        if (extra == 2) {
            r.id = kRowKeyZelda;
            r.key = "bind.zelda";
            r.label = "Phantom Zelda";
            r.value = capture == me ? tr("Press a key...", "Pulsa una tecla...") : menu_key_name(s.buttons.zelda_key);
            r.verb = tr("Change", "Cambiar");
            r.choices = {tr("Change", "Cambiar")};
            r.enabled = {true};
            r.help = tr("With Phantom Zelda: her path, her stick or, in Direct, her turn (Game: Phantom Zelda controls). "
                        "Press Enter, then the key.",
                        "Con Phantom Zelda: su ruta, su palanca o, en Directo, su turno (Juego: Controles de Phantom Zelda). "
                        "Pulsa Enter y luego la tecla.");
            out.push_back(std::move(r));
            continue;
        }
        r.id = extra ? kRowKeyLid : kRowKeyBlow;
        r.key = extra ? "bind.lid" : "bind.blow";
        r.label = extra ? tr("Close the lid", "Cerrar la tapa") : tr("Blow (microphone)", "Soplar (micrófono)");
        const int sc = extra ? s.buttons.lid_key : s.buttons.blow_key;
        r.value = capture == me ? tr("Press a key...", "Pulsa una tecla...") : menu_key_name(sc);
        if (!extra && s.buttons.blow_key == 16 /* M */) r.value += tr(", N shouts", ", N grita");
        r.verb = tr("Change", "Cambiar");
        r.choices = {tr("Change", "Cambiar")};
        r.enabled = {true};
        r.help = extra ? tr("Held, the DS is closed (the game's lid puzzles). Press Enter, then the key.",
                            "Mantenida, la DS se cierra (acertijos de la tapa). Pulsa Enter y luego la tecla.")
                       : tr("Blows into the microphone (candles, the windmill). Press Enter, then the key.",
                            "Sopla en el micrófono (velas, el molino). Pulsa Enter y luego la tecla.");
        if (!extra) r.section = tr("THE DS ITSELF", "LA PROPIA DS");
        out.push_back(std::move(r));
    }
    {
        MenuRow m;
        m.kind = RowKind::Capture;
        m.id = kRowKeyCursor;
        m.key = "bind.cursor";
        m.label = tr("Show / hide mouse cursor", "Mostrar / ocultar cursor");
        m.badge = "PC";
        m.value = capture == kDsButtons + 3 ? tr("Press a key...", "Pulsa una tecla...")
                  : s.buttons.cursor_key ? menu_key_name(s.buttons.cursor_key) : tr("None", "Ninguna");
        m.verb = tr("Change", "Cambiar");
        m.choices = {tr("Change", "Cambiar")};
        m.enabled = {true};
        m.help = tr("Hides the mouse cursor while playing, or brings it back: the Mouse cursor setting. Press Enter, then the "
                    "key; its own key again: none.",
                    "Oculta el cursor del ratón al jugar o lo devuelve: el ajuste Cursor del ratón. Pulsa Enter y luego la "
                    "tecla; la misma otra vez: ninguna.");
        MenuRow c = m;
        out.push_back(std::move(m));
        c.id = kRowKeyCenter;
        c.key = "bind.center";
        c.label = tr("Recenter mouse", "Centrar el ratón");
        c.value = capture == kCaptureCenter ? tr("Press a key...", "Pulsa una tecla...")
                  : s.buttons.center_key ? menu_key_name(s.buttons.center_key) : tr("None", "Ninguna");
        c.help = tr("Puts the mouse pointer back in the middle of the screen: for a gyro used as a mouse. Press Enter, then "
                    "the key; its own key again: none.",
                    "Devuelve el puntero del ratón al centro de la pantalla: para un giroscopio usado como ratón. Pulsa Enter "
                    "y luego la tecla; la misma otra vez: ninguna.");
        out.push_back(std::move(c));
    }
    if (s.game == MenuGame::PhantomHourglass || !s.europe) {
        static const char* const kItemKeys[kMaxItemKeys] = {"bind.item.0", "bind.item.1", "bind.item.2", "bind.item.3",
                                                            "bind.item.4", "bind.item.5", "bind.item.6"};
        const bool is_ph = s.game == MenuGame::PhantomHourglass;
        const int count = is_ph ? kPhItemKeys : kStItemKeys;
        const char* const* labels = is_ph ? kPhItemNames : kStItemNames;
        for (int i = 0; i < count; i++) {
            MenuRow it;
            it.kind = RowKind::Capture;
            it.id = kRowKeyItem0 + i;
            it.key = kItemKeys[i];
            it.label = labels[i];
            it.badge = "PC";
            const int sc = s.buttons.item_key[size_t(i)];
            it.value = capture == kDsButtons + 4 + i ? tr("Press a key...", "Pulsa una tecla...")
                       : sc ? menu_key_name(sc) : tr("None", "Ninguna");
            it.verb = tr("Change", "Cambiar");
            it.choices = {tr("Change", "Cambiar")};
            it.enabled = {true};
            it.help = tr("On foot, puts this item straight into Link's hand if he has it. A key or mouse button already in use swaps places.",
                         "A pie, pone este objeto directamente en la mano de Link si lo tiene. Si la tecla o botón ya está en uso, intercambia su lugar.");
            if (i == 0) it.section = tr("ITEMS", "OBJETOS");
            out.push_back(std::move(it));
        }
    }
    MenuRow r = action(kRowKeyReset, "bind.key_reset", tr("Reset keyboard keys", "Restablecer teclas del teclado"),
                       tr("Reset", "Restablecer"),
                       tr("Puts every key back as it was at first. Gamepad buttons are kept.",
                          "Devuelve todas las teclas a su valor inicial. Los botones del mando se conservan."),
                       Applies::AtOnce);
    r.kept = Kept::Settings;
    r.danger = true;
    r.confirm = tr("Reset every keyboard key?", "¿Restablecer todas las teclas del teclado?");
    r.confirm_verb = tr("Reset", "Restablecer");
    out.push_back(std::move(r));
}

void dev_rows(const MenuState& s, std::vector<MenuRow>& out) {
    bool first = true;
    for (int i = 0; i < ntr::dev::kRowCount; i++) {
        if (!ntr::dev::row_shown(i, s.dev)) continue;
        ntr::dev::RowView v = ntr::dev::row(i, s.dev);
        MenuRow r;
        r.id = kRowDev0 + i;
        r.key = kDevKeys[i];
        r.label = v.label;
        r.choices = v.choices;
        r.chosen = v.chosen;
        r.enabled = v.enabled;
        r.applies = Applies::Action;
        r.kept = Kept::Session;
        r.badge = "";
        const bool stepper = v.choices.size() >= 3 && v.choices[0] == "<" && v.choices[2] == ">";
        if (i == ntr::dev::kOverlay) {
            r.kind = RowKind::Toggle;
            r.applies = Applies::AtOnce;
            r.help = "Live information over the game: where the player is, the frame, the build. Developer only.";
        } else if (i == ntr::dev::kSpeed) {
            r.kind = RowKind::Choice;
            r.applies = Applies::AtOnce;
            r.help = "Runs the game faster, for getting somewhere in testing. Max has no limit. Developer only.";
        } else if (i == ntr::dev::kSandboxFile1 || i == ntr::dev::kSandboxFile2) {
            r.kind = RowKind::Info;
            r.value = v.choices.empty() ? "" : v.choices[0];
            r.label = i == ntr::dev::kSandboxFile1 ? "File 1" : "File 2";
        } else if (stepper) {
            r.kind = RowKind::Stepper;
            r.value = v.choices[1];
            r.verb = v.choices.size() > 3 ? v.choices[3] : "";
            r.help = "Left and Right pick; A does the first action, X and Y the others. Developer only.";
        } else {
            r.kind = RowKind::Buttons;
            r.help = "Left and Right pick a button; A does it. Developer only.";
        }
        if (r.label.empty()) {
            switch (i) {
                case ntr::dev::kStateList: r.label = "Dev state"; break;
                case ntr::dev::kActions: r.label = "Debug"; break;
                case ntr::dev::kWarpPlace: r.label = "Warp: map and entrance"; break;
                default: r.label = "Developer"; break;
            }
        }
        if (first) r.section = "DEVELOPER (TESTING ONLY)", first = false;
        if (i == ntr::dev::kJump || i == ntr::dev::kWarp) r.section = i == ntr::dev::kJump ? "TEST STATES" : "WARP";
        if (i == ntr::dev::kOverlay) r.section = "DEBUG";
        out.push_back(std::move(r));
        if (i == ntr::dev::kSpeed) {
            MenuRow u = toggle(kRowUnpaced, "info.unpaced", tr("Unpaced (testing only)", "Sin límite de velocidad (pruebas)"), s.unpaced,
                   tr("No frame limit and no sound: the game runs as fast as it can. Gameplay bugs may happen. Not kept: "
                      "every start is paced again.",
                      "Sin límite de cuadros ni sonido: el juego corre al máximo. Puede haber fallos. No se guarda: "
                      "al reiniciar vuelve a su velocidad normal."));
            u.badge = "SESSION";
            u.applies = Applies::Session;
            u.kept = Kept::Session;
            out.push_back(std::move(u));
        }
    }
}

void info_rows(const MenuState& s, std::vector<MenuRow>& out) {
    // (the menu's own buttons first: they are what a lost player opens this tab for)
    MenuRow r = info(kRowInfoButtons, "info.buttons", tr("Buttons outside this menu", "Botones fuera de este menú"),
             tr("Start: the Adventure menu (or the game's Menu button). Select + Start or Guide: this menu. ",
                "Start: el menú de aventura (o el botón Menú del juego). Select + Start o Guía: este menú. ") +
             swap_button(s) +
             tr(": swap screens, in Single the map (hold: the minimap). ", ": cambiar pantallas, en Única el mapa (mantener: minimapa). ") +
             blow_button(s) +
             (s.buttons.blow_key > 0 ? tr(" or ", " o ") + menu_key_name(s.buttons.blow_key) : std::string()) +
             tr(": blow. ", ": soplar. ") + swap_button(s) + " + " + blow_button(s) +
             tr(" or N: shout. F1 or Esc: this menu. F5 saves a state, F8 loads it, F9 continues.",
                " o N: gritar. F1 o Esc: este menú. F5 guarda estado, F8 lo carga, F9 sigue."));
    r.section = tr("HELP", "AYUDA");
    out.push_back(std::move(r));
    out.push_back(info(kRowInfoMenu, "info.menu",
                       tr("In this menu", "En este menú"),
                       tr("D-pad or stick: move and change. A: choose. B: back. L and R: tabs. Start: close.",
                          "Cruceta o palanca: mover y cambiar. A: elegir. B: atrás. L y R: pestañas. Start: cerrar.")));
    r = info(kRowInfoBuild, "info.build", tr("Version", "Versión"),
             s.build.empty() ? tr("unknown", "desconocida") : s.build);
    r.section = tr("THIS GAME", "ESTE JUEGO");
    out.push_back(std::move(r));
    if (!s.rom_name.empty()) out.push_back(info(kRowInfoRom, "info.rom", tr("Game", "Juego"), s.rom_name));
    r = toggle(kRowDevTab, "info.dev", tr("Developer tab", "Pestaña de desarrollo"), s.dev_tab,
                         tr("Shows the DEV tab: test states, the dev sandbox, warps and the debug overlay. For testing "
                            "only: gameplay bugs may happen there. Kept until you turn it off.",
                            "Muestra la pestaña DEV: estados de prueba, entorno dev, saltos y depuración. Solo para "
                            "pruebas: puede haber fallos. Se guarda hasta que la apagues."));
    r.section = tr("TESTING", "PRUEBAS");
    out.push_back(std::move(r));
}

}  // namespace

std::string pad_label(const std::array<int, 4>& face, int pad) {
    const char* const kFace[] = {
        "", "A", "B", "X", "Y", tr_c("Cross", "Cruz"), tr_c("Circle", "Círculo"), tr_c("Square", "Cuadrado"),
        tr_c("Triangle", "Triángulo")};
    if (pad >= kPadSouth && pad <= kPadNorth) {
        const int l = face[size_t(pad)];
        if (l > 0 && l < int(std::size(kFace))) return kFace[l];
    }
    return pad_short(pad);
}

std::string (*menu_key_name)(int scancode) = default_key_name;

const char* menu_tab_name(MenuTab t) {
    switch (t) {
        case MenuTab::Game: return tr_c("GAME", "JUEGO");
        case MenuTab::Display: return tr_c("DISPLAY", "PANTALLA");
        case MenuTab::Graphics: return tr_c("GRAPHICS", "GRÁFICOS");
        case MenuTab::Audio: return tr_c("AUDIO", "AUDIO");
        case MenuTab::Controls: return tr_c("CONTROLS", "CONTROLES");
        case MenuTab::Accessibility: return tr_c("ACCESSIBILITY", "ACCESIBILIDAD");
        case MenuTab::States: return tr_c("STATES", "GUARDADOS");
        case MenuTab::Trophies: return tr_c("TROPHIES", "TROFEOS");
        case MenuTab::Dev: return "DEV";
        case MenuTab::Info: return "INFO";
        default: return "";
    }
}

const char* menu_tab_intro(MenuTab t) {
    switch (t) {
        case MenuTab::Game: return tr_c("Play, language and this session.", "Juego, idioma y esta sesión.");
        case MenuTab::Display: return tr_c("How the two screens fill your display.", "Cómo llenan tu pantalla las dos pantallas.");
        case MenuTab::Graphics: return tr_c("How the game is drawn. Higher is not always faster.", "Cómo se dibuja el juego. Más alto no siempre es más rápido.");
        case MenuTab::Audio: return tr_c("How loud the game is, and which part of it.", "Qué tan fuerte suena el juego, y qué parte.");
        case MenuTab::Controls: return tr_c("Buttons, sticks and the pointer.", "Botones, palancas y el puntero.");
        case MenuTab::Accessibility: return tr_c("Help in the game, and text that is easier to read.", "Ayuda en el juego y textos más fáciles de leer.");
        case MenuTab::States: return tr_c("Twelve save states of your own, apart from the game's saves.", "Doce estados guardados propios, aparte de las partidas del juego.");
        case MenuTab::Trophies: return tr_c("The game's achievements, kept on this device.", "Los logros del juego, guardados en este dispositivo.");
        case MenuTab::Dev: return tr_c("For testing only: gameplay bugs may happen.", "Solo para pruebas: pueden ocurrir fallos.");
        case MenuTab::Info: return tr_c("This build, and the buttons outside this menu.", "Esta compilación y los botones fuera de este menú.");
        default: return "";
    }
}

bool menu_tab_shown(MenuTab t, const MenuState& s) { return t != MenuTab::Dev || s.dev.on || s.dev_tab; }

const char* applies_text(Applies a) {
    switch (a) {
        case Applies::AtOnce: return tr_c("at once", "al instante");
        case Applies::NextLaunch: return tr_c("next launch", "próximo inicio");
        case Applies::Session: return tr_c("now, this run only", "ahora, solo esta sesión");
        case Applies::Action: return tr_c("when chosen", "al elegirlo");
        default: return "";
    }
}

const char* kept_text(Kept k) {
    switch (k) {
        case Kept::Settings: return tr_c("settings, this game", "ajustes, este juego");
        case Kept::Session: return tr_c("not kept", "no se guarda");
        case Kept::OwnFile: return tr_c("its own file", "su propio archivo");
        default: return "";
    }
}

std::vector<MenuRow> build_rows(const MenuState& s, MenuTab tab, MenuPage page, int capture) {
    std::vector<MenuRow> out;
    switch (tab) {
        case MenuTab::Game: game_rows(s, out); break;
        case MenuTab::Display: display_rows(s, out); break;
        case MenuTab::Graphics: graphics_rows(s, out); break;
        case MenuTab::Audio: audio_rows(s, out); break;
        case MenuTab::Controls:
            if (page == MenuPage::PadButtons) pad_page_rows(s, out, capture);
            else if (page == MenuPage::KeyboardKeys) key_page_rows(s, out, capture);
            else controls_rows(s, out, capture);
            break;
        case MenuTab::Accessibility: accessibility_rows(s, out); break;
        case MenuTab::Dev: dev_rows(s, out); break;
        case MenuTab::Info: info_rows(s, out); break;
        default: break;
    }
    return out;
}

MenuResult choose_row(int id, int c, MenuState& s) {
    if (id >= kRowDev0 && id <= kRowDevLast) {  // (the shared developer rows: what they ask, in s.dev.action)
        switch (ntr::dev::choose(id - kRowDev0, c, s.dev)) {
            case ntr::dev::Action::None: return MenuResult::None;
            case ntr::dev::Action::Changed: return MenuResult::Changed;
            case ntr::dev::Action::ReportBug: return MenuResult::ReportBug;
            default: return MenuResult::Dev;
        }
    }
    switch (id) {
        case kRowResume: return MenuResult::Close;
        case kRowContinue: return s.resume_time.empty() ? MenuResult::None : MenuResult::Continue;
        case kRowReport: return MenuResult::ReportBug;
        case kRowQuit: return MenuResult::Quit;
        case kRowLanguage: {
            const int* codes = s.europe ? kEurLanguages : kUsaLanguages;
            const int count = s.europe ? 6 : 4;
            if (c < 0 || c >= count) return MenuResult::None;
            s.language = codes[c];
            break;
        }
        case kRowShip: s.boat = (s.boat & ~1) | (c == 1 ? 1 : 0); break;
        case kRowTrain: s.train = (s.train & ~1) | (c == 1 ? 1 : 0); break;
        case kRowTrainSpeed:
            if (s.rom_patched || c < 0 || c > 2) return MenuResult::None;
            s.train_speed = c;
            break;
        case kRowTrainDetent:
            if (!(s.train & 1)) return MenuResult::None;
            s.train = (s.train & ~2) | (c == 1 ? 2 : 0);
            break;
        case kRowTrainQueue:
            if (!(s.train & 1)) return MenuResult::None;
            s.train = (s.train & ~4) | (c == 1 ? 4 : 0);
            break;
        case kRowAutoDuet: s.auto_duet = c == 1; break;
        case kRowAutoBlow: s.auto_blow = c == 1; break;
        case kRowFluteButtons:
            if (!s.flute_buttons_ok) return MenuResult::None;
            s.flute_buttons = c == 1;
            break;
        case kRowFluteSong:
            if (c == 0 || c == 2) {
                s.flute_song = (std::clamp(s.flute_song, 0, 4) + (c == 0 ? 4 : 1)) % 5;
                break;
            }
            return c == 3 ? MenuResult::FluteSong : MenuResult::None;  // (Play only, not the name)
        case kRowScreen:
            if (c < 0 || c > 4) return MenuResult::None;
            s.layout = ntr::Layout(c);
            break;
        case kRowFullscreen: s.fullscreen = c == 1; break;
        case kRowStretch: s.stretch = c == 1; break;
        case kRowPicture: s.smooth = c == 1; break;
        case kRowHdText: s.hd_text = c == 1; break;
        case kRowSubtitles: s.subtitles = c == 1; break;
        case kRowMinimap: s.minimap = c == 1; break;
        case kRowMinimapHints: s.minimap_hints = c == 1; break;
        case kRowVehicleHints: s.vehicle_hints = c == 1; break;
        case kRowTrophyPopups: s.trophy_popups = c == 1; break;
        case kRowLid: return MenuResult::PulseLid;
        case kRowMinimapEdit:
            if (!s.minimap || s.layout == ntr::Layout::Both || s.layout == ntr::Layout::Single ||
                s.layout == ntr::Layout::Auto)
                return MenuResult::None;
            return MenuResult::MinimapEdit;
        case kRowFps:
            if (c < 0 || c > 4) return MenuResult::None;
            s.fps = c != 0;
            if (c) s.fps_corner = c - 1;
            break;
#ifdef __SWITCH__
        case kRowRenderer:
            s.gpu = c == 1;
            s.compute = false;
            break;
        case kRowResolution:
            if (!s.gpu || s.compute || c < 0 || c > 3) return MenuResult::None;
            s.scale = c + 1;
            break;
        case kRowTextures:
            if (c != 0 && (!s.gpu || s.compute)) return MenuResult::None;
            s.textures = std::clamp(c, 0, 3);
            break;
#else
        case kRowRenderer:
            if (c >= 1 && s.gpu_failed) return MenuResult::None;
            if (c < 0 || c > 1) return MenuResult::None;
            s.gpu = c == 1;
            s.compute = false;
            break;
        case kRowResolution:
            if (!s.gpu || c <= 0 || c > 4) return MenuResult::None;  // (1x is the software renderer's)
            s.scale = kScales[c - 1];
            break;
        case kRowTextures:
            if (c != 0 && (!s.gpu || s.compute)) return MenuResult::None;  // (the OpenGL renderer only)
            s.textures = std::clamp(c, 0, 7);
            break;
        case kRowLinkClothes: {
            const int max_c = s.game == MenuGame::SpiritTracks ? 3 : 2;
            if (c != 0 && (!s.gpu || !s.link_clothes_ok)) return MenuResult::None;
            s.link_clothes = std::clamp(c, 0, max_c);
            break;
        }
#endif
        case kRowFixes:
            if ((c & 1) && !s.gpu) return MenuResult::None;
            s.fixes = std::clamp(c, 0, 3);
            break;
        case kRowFrameRate:
            s.frame_rate = std::clamp(c, 0, 5);
            s.interp = s.frame_rate > 0;
            break;
        case kRowVsync:
            s.vsync = c == 1;
            break;
        case kRowSmoothCuts:
            s.smooth_cuts = c == 1;
            break;
        case kRowWide:
#ifdef __SWITCH__
            return MenuResult::None;
#else
            if (c < 0 || c > 3 || (c != 0 && !s.gpu)) return MenuResult::None;
            s.wide = c != 0;
            if (s.wide) s.wide_mode = kWideModes[c];
            break;
#endif
        case kRowCinemaBars:
            if (c != 0 && !s.gpu) return MenuResult::None;
            s.cinema_bars = std::clamp(c, 0, 2);
            break;
        case kRowCinemaDof:
            if (c != 0 && (!s.gpu || s.compute)) return MenuResult::None;
            s.cinema_dof = std::clamp(c, 0, 2);
            break;
        case kRowRtLight:
            if (c == 1 && (!s.gpu || s.compute)) return MenuResult::None;
            s.rt_light = c == 1;
            break;
        case kRowContactShadows:
            if (c != 0 && (!s.gpu || s.compute)) return MenuResult::None;
            s.contact_shadows = std::clamp(c, 0, 2);
            break;
        case kRowGlow:
            if (c != 0 && (!s.gpu || s.compute)) return MenuResult::None;
            s.glow = std::clamp(c, 0, 2);
            break;
        case kRowScreenFilter:
            s.screen_filter = std::clamp(c, 0, kScreenFilterCount - 1);
            break;
        case kRowFilterStrength:
            if (!screen_filter_has_strength(ScreenFilter(std::clamp(s.screen_filter, 0, kScreenFilterCount - 1))))
                return MenuResult::None;
            s.filter_strength = std::clamp(c, 0, 10) * 10;
            break;
        case kRowUpscaler:
            s.upscaler = std::clamp(c, 0, kUpscalerCount - 1);
            break;
        case kRowUpscalerSharpness:
            if (Upscaler(std::clamp(s.upscaler, 0, kUpscalerCount - 1)) == Upscaler::Off ||
                ScreenFilter(std::clamp(s.screen_filter, 0, kScreenFilterCount - 1)) != ScreenFilter::None)
                return MenuResult::None;
            s.upscaler_sharpness = std::clamp(c, 0, 10) * 10;
            break;
        case kRowLinkOutfit:
            if (!s.link_outfit_ok) return MenuResult::None;
            s.link_outfit = std::clamp(c, 0, 2);
            break;
        case kRowMasterVolume:
            s.master_volume = std::clamp(c, 0, 10) * 10;
            break;
        case kRowMusicVolume: s.music_volume = std::clamp(c, 0, 10) * 10; break;
        case kRowSfxVolume: s.sfx_volume = std::clamp(c, 0, 10) * 10; break;
        case kRowBeepVolume: s.beep_volume = std::clamp(c, 0, 10) * 10; break;
        case kRowMuteBackground: s.mute_background = c == 1; break;
        case kRowAudioMode: s.audio_mode = std::clamp(c, 0, 4); break;
        case kRowMusic: s.music = std::clamp(c, 0, 2); break;
        case kRowAudioQuality:
            if (s.audio_mode == 0) return MenuResult::None;
            s.audio_quality = std::clamp(c, 0, 1);
            break;
        case kRowAudioReset:
            s.master_volume = s.music_volume = s.sfx_volume = s.beep_volume = 100;
            s.mute_background = false;
            s.audio_mode = 0;
            s.audio_quality = 0;
            s.music = 0;
            break;
        case kRowPadMode: s.pad_mode = std::clamp(c, 0, 2); break;
        case kRowPadPlay:
            if (c == 1 && s.rom_patched) return MenuResult::None;
            s.pad_play = c == 1;
            break;
        case kRowStick: s.stick = c == 1; break;
        case kRowPointerSpeed: s.pointer_speed = std::clamp(c, 0, 2); break;
        case kRowVirtualStylus: s.virtual_stylus = std::clamp(c, 0, 2); break;
        case kRowChoiceSelect: s.choice_select = c == 1; break;
        case kRowStartHold: s.start_hold = c == 1; break;
        case kRowAimMode: s.aim_mode = std::clamp(c, 0, 3); break;
        case kRowAimSpeed: s.aim_speed = std::clamp(c, 0, 4); break;
        case kRowBombchuMode: s.bombchu_mode = std::clamp(c, 0, 1); break;
        case kRowItemReady:
        case kRowItemHold: s.item_hold = std::clamp(c, 0, 1); break;
        case kRowCannonAssist: s.cannon_assist = c == 1; break;
        case kRowQuickCycle: s.quick_cycle = c == 1; break;
        case kRowWheelCycle: s.wheel_cycle = std::clamp(c, 0, 2); break;
        case kRowLockOn: s.lock_on = c == 1; break;
        case kRowPadLayout:
            if (c == 0) ntr::apply_pad_layout(s.buttons, ntr::PadLayout::Nintendo);
            else if (c == 1) ntr::apply_pad_layout(s.buttons, ntr::PadLayout::Xbox);
            else return MenuResult::None;  // ("Custom" only shows the map is neither)
            break;
        case kRowKeyLayout:
            if (c == 0) ntr::apply_default_keys(s.buttons);
            else if (c == 1) ntr::apply_wasd_keys(s.buttons);
            else return MenuResult::None;
            break;
        case kRowBindReset: s.buttons = ntr::default_button_map(), s.vehicle_reset = true; break;
        case kRowPadReset: s.buttons = ntr::default_button_map(); break;
        case kRowKeyReset: ntr::apply_default_keys(s.buttons); break;
        case kRowUnpaced: s.unpaced = c == 1; break;
        case kRowAutosave: s.autosave = kAutosaveMinutes[std::clamp(c, 0, 4)]; break;
        case kRowMenuPause: s.menu_pause = c == 1; break;
        case kRowTextSpeed: s.text_speed = std::clamp(c, 0, 2); break;
        case kRowDizziness: s.dizziness = c == 1; break;
        case kRowHeroMode: s.hero_mode = c == 1; break;
        case kRowClock:
            if (c == 0 || c == 2) {
                if (!clock_step(s, c == 0 ? -1 : 1)) return MenuResult::None;
            }
            else if (c == 3) s.clock = s.clock >= 0 ? -1 : clock_hour(s), s.clock_days = 0;
            else return MenuResult::None;
            break;
        case kRowClockNext:
            if (!clock_step(s, 24)) return MenuResult::None;
            break;
        case kRowMouse: s.mouse = std::clamp(c, 0, 2); break;
        case kRowMouseCursor: s.mouse_cursor = std::clamp(c, 0, 1); break;
        case kRowDevTab: s.dev_tab = c == 1; break;
        case kRowSailSpeed:
            if (c < 0 || c > 2) return MenuResult::None;
            s.sail_speed = c;
            break;
        case kRowSeaCam: s.sea_cam_invert = c == 1; break;
        case kRowFishing: s.fishing_assist = c == 1; break;
        case kRowAutoHourglass: s.auto_hourglass = c == 1; break;
        case kRowAutoPuzzles: s.auto_puzzles = c == 1; break;
        case kRowGoron: s.goron_direct = c == 1; break;
        case kRowFreeSailing:
            s.free_sailing = c == 1;
            break;
        case kRowSailingCalls:
            if (!s.free_sailing) return MenuResult::None;
            s.sailing_calls = c == 1;
            break;
        case kRowFreeCam:
            if (c == 1 && s.europe && s.game == MenuGame::SpiritTracks) return MenuResult::None;
            s.free_cam = c == 1;
            break;
        case kRowAdventureMenu:
            if (c == 1 && s.europe && s.game == MenuGame::SpiritTracks) return MenuResult::None;
            s.adventure_menu = c == 1;
            break;
        case kRowRumble: s.rumble = c == 1; break;
        case kRowActionPrompt:
            s.action_prompt = c == 1;
            break;
        case kRowPromptStyle: s.prompt_style = std::clamp(c, 0, 3); break;
        case kRowButtonText: s.button_text = c == 1; break;
        case kRowButtonIcons: s.button_icons = c == 1; break;
        case kRowTwoScreen: (s.layout == Layout::Single ? s.single_one_camera : s.one_camera) = c == 1; break;
        case kRowZeldaMove:
            if (!s.zelda_ok) return MenuResult::None;
            s.zelda_move = std::clamp(c, 0, 2);
            break;
        default: return MenuResult::None;
    }
    return MenuResult::Changed;
}

}  // namespace ntr
