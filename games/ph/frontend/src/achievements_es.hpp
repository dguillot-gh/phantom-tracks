// The achievements in Spanish, in the catalogue's order (achievements.cpp): with the names the game itself uses in its
// Spanish (Siwan, el Reloj Espectral, los cristales de poder, Braaz, Griock ...).
// Data only, no dependencies: achievements.cpp indexes it by an achievement's number - 1 and checks its length against
// Achievements::kCount.
#pragma once

namespace ph {

// One achievement's Spanish title and description (UTF-8; tr() turns them to the menu font's Latin-1).
struct AchievementSpanish {
    const char* title;
    const char* description;
};
inline constexpr AchievementSpanish kAchievementsSpanish[] = {
    {"┬┐Permiso? ┬┐Para qu├⌐?", "Aprende a usar la espada con Siwan tras asaltar su almac├⌐n."},
    {"Cazatesoros", "Consigue seis tipos de tesoro."},
    {"En busca del poder", "Re├║ne 10 cristales de poder."},
    {"Omnipotencia", "Re├║ne los 20 cristales de poder."},
    {"En busca de la sabidur├¡a", "Re├║ne 10 cristales de sabidur├¡a."},
    {"Omnisciencia", "Re├║ne los 20 cristales de sabidur├¡a."},
    {"En busca del valor", "Re├║ne 10 cristales de valor."},
    {"Omnivalor", "Re├║ne los 20 cristales de valor."},
    {"Africus", "Consigue la carta n├íutica del mar del suroeste."},
    {"Corus", "Consigue la carta n├íutica del mar del noroeste."},
    {"Vulturnus", "Consigue la carta n├íutica del mar del sureste."},
    {"Caecias", "Consigue la carta n├íutica del mar del noreste."},
    {"Tierra quemada", "Derrota a Braaz sin curarte."},
    {"Oculto en la llama", "Libera al Esp├¡ritu del Poder."},
    {"Visi├│n de tinieblas", "Rescata a Astrid, la vidente de la Isla del Fuego."},
    {"┬íAh├¡ te va de vuelta!", "Consigue el bumer├ín."},
    {"Tempus fugit", "Consigue el Reloj Espectral."},
    {"┬íFuego a discreci├│n!", "Compra el ca├▒├│n de Eddo."},
    {"┬íHasta el centro de la Tierra!", "Consigue la pala."},
    {"Adonde sopla el viento", "Llega por primera vez a la Isla del Viento."},
    {"┬íY cataplum!", "Consigue las bombas."},
    {"Mecha corta", "Derrota a Cicl├│ctopos en menos de 45 segundos."},
    {"Oculto en el viento", "Libera al Esp├¡ritu de la Sabidur├¡a."},
    {"Las arenas del tiempo", "Junta 25 minutos de arena vital en el Reloj Espectral."},
    {"Reflejo mental", "Resuelve el emblema de la 2.a parte del Templo del Rey del Mar."},
    {"Cuesta un ojo de la cara", "Compra la gr├║a para tesoros."},
    {"Orgullo de arquero", "Consigue el arco."},
    {"Minimalista", "Derrota a Crustanos usando una flecha como mucho."},
    {"Oculto en el olvido", "Libera al Esp├¡ritu del Valor."},
    {"Ruptura cu├ídruple", "Gana el peloteo y la llave Fantasma con 36 espadazos o menos."},
    {"Petrafobia", "Encuentra a Tetra."},
    {"Dos seguidas", "Consigue la carta del noreste sin el saco de bombuchus ni la garra."},
    {"Demolici├│n de precisi├│n", "Consigue el saco de bombuchus."},
    {"Relevo perfecto", "Dongorongo, fase 1: cambia de personaje 8 veces como mucho."},
    {"┬┐Y por qu├⌐ no le disparas?", "Dongorongo, fase 2: no uses la espada contra ├⌐l."},
    {"Mineral sangu├¡neo", "Consigue la Bermellina."},
    {"┬íQu├⌐ garra!", "Consigue la garra."},
    {"M├ís vale una cabeza que dos", "Derrota a Griock y toma su arena vital sin recibir da├▒o."},
    {"Mineral lacrimal", "Consigue la Azurina."},
    {"Cartograf├¡a novata", "Re├║ne tres mapas del tesoro."},
    {"Cartograf├¡a aplicada", "Re├║ne siete mapas del tesoro."},
    {"Cartograf├¡a veterana", "Re├║ne quince mapas del tesoro."},
    {"Cartograf├¡a legendaria", "Re├║ne los treinta y un mapas del tesoro."},
    {"┬íAlto!", "Consigue el martillo."},
    {"┬íHora del martillo!", "Derrota a Eox en 2:30 o menos."},
    {"Mineral sudor├¡fico", "Consigue la Aquanina."},
    {"Pulso de gr├║a", "Saca un tesoro del mar sin da├▒ar la gr├║a."},
    {"Exploramundos", "Descubre todas las islas desconocidas."},
    {"Rueda, rueda, rueda", "Termina el S├║per eslalon Goron en 30 segundos o menos."},
    {"Hasta los dientes", "Consigue todas las mejoras de bombas, bombuchus y carcaj."},
    {"Rompecorazones", "Re├║ne los trece contenedores de coraz├│n."},
    {"Segunda intenci├│n", "Da 90 golpes seguidos en el entrenamiento sin que te toquen."},
    {"Puerto de acci├│n", "Logra 2640 puntos en el minijuego del ca├▒├│n."},
    {"Pesca de renombre", "Pesca las cinco especies principales."},
    {"Sobre el vendaval", "Encuentra las seis ranas doradas."},
    {"Doble hero├¡smo", "Da m├ís de 200 golpes en el entrenamiento."},
    {"Punter├¡a fina", "Logra una racha de 25 o m├ís en la galer├¡a de tiro."},
    {"Exorcismo a fondo", "Logra 2000 puntos o m├ís en la galer├¡a de tiro."},
    {"Ars bellica", "Consigue el Esgrimidorium."},
    {"Cazaespectros", "Forja la Espada del M├ís All├í."},
    {"La virtud del equilibrio", "Sube al nivel 2 los poderes de todos los esp├¡ritus."},
    {"Camino impecable", "Completa el Templo del Rey del Mar con 25:00 en el Reloj Espectral."},
    {"Voluntad a prueba", "Completa el Templo del Rey del Mar en 5:30 sin recargar arena."},
    {"Matasanguijuelas", "Bellum, fase 1: que tu vida no baje tres corazones del m├íximo."},
    {"El Bar├│n Verde", "Bellum, fase 2: que no da├▒en tu barco m├ís de seis veces."},
    {"Defensa de los mares", "Bellum, fase final: pierde menos de 3 corazones, sin esp├¡ritus."},
    {"Un deseo de libertad", "Libra al mundo del Rey del Mar de la influencia de Bellum."},
};

}  // namespace ph
