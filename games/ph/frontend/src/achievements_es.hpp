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
    {"¿Permiso? ¿Para qué?", "Aprende a usar la espada con Siwan tras asaltar su almacén."},
    {"Cazatesoros", "Consigue seis tipos de tesoro."},
    {"En busca del poder", "Reúne 10 cristales de poder."},
    {"Omnipotencia", "Reúne los 20 cristales de poder."},
    {"En busca de la sabiduría", "Reúne 10 cristales de sabiduría."},
    {"Omnisciencia", "Reúne los 20 cristales de sabiduría."},
    {"En busca del valor", "Reúne 10 cristales de valor."},
    {"Omnivalor", "Reúne los 20 cristales de valor."},
    {"Africus", "Consigue la carta náutica del mar del suroeste."},
    {"Corus", "Consigue la carta náutica del mar del noroeste."},
    {"Vulturnus", "Consigue la carta náutica del mar del sureste."},
    {"Caecias", "Consigue la carta náutica del mar del noreste."},
    {"Tierra quemada", "Derrota a Braaz sin curarte."},
    {"Oculto en la llama", "Libera al Espíritu del Poder."},
    {"Visión de tinieblas", "Rescata a Astrid, la vidente de la Isla del Fuego."},
    {"¡Ahí te va de vuelta!", "Consigue el bumerán."},
    {"Tempus fugit", "Consigue el Reloj Espectral."},
    {"¡Fuego a discreción!", "Compra el cañón de Eddo."},
    {"¡Hasta el centro de la Tierra!", "Consigue la pala."},
    {"Adonde sopla el viento", "Llega por primera vez a la Isla del Viento."},
    {"¡Y cataplum!", "Consigue las bombas."},
    {"Mecha corta", "Derrota a Ciclóctopos en menos de 45 segundos."},
    {"Oculto en el viento", "Libera al Espíritu de la Sabiduría."},
    {"Las arenas del tiempo", "Junta 25 minutos de arena vital en el Reloj Espectral."},
    {"Reflejo mental", "Resuelve el emblema de la 2.a parte del Templo del Rey del Mar."},
    {"Cuesta un ojo de la cara", "Compra la grúa para tesoros."},
    {"Orgullo de arquero", "Consigue el arco."},
    {"Minimalista", "Derrota a Crustanos usando una flecha como mucho."},
    {"Oculto en el olvido", "Libera al Espíritu del Valor."},
    {"Ruptura cuádruple", "Gana el peloteo y la llave Fantasma con 36 espadazos o menos."},
    {"Petrafobia", "Encuentra a Tetra."},
    {"Dos seguidas", "Consigue la carta del noreste sin el saco de bombuchus ni la garra."},
    {"Demolición de precisión", "Consigue el saco de bombuchus."},
    {"Relevo perfecto", "Dongorongo, fase 1: cambia de personaje 8 veces como mucho."},
    {"¿Y por qué no le disparas?", "Dongorongo, fase 2: no uses la espada contra él."},
    {"Mineral sanguíneo", "Consigue la Bermellina."},
    {"¡Qué garra!", "Consigue la garra."},
    {"Más vale una cabeza que dos", "Derrota a Griock y toma su arena vital sin recibir daño."},
    {"Mineral lacrimal", "Consigue la Azurina."},
    {"Cartografía novata", "Reúne tres mapas del tesoro."},
    {"Cartografía aplicada", "Reúne siete mapas del tesoro."},
    {"Cartografía veterana", "Reúne quince mapas del tesoro."},
    {"Cartografía legendaria", "Reúne los treinta y un mapas del tesoro."},
    {"¡Alto!", "Consigue el martillo."},
    {"¡Hora del martillo!", "Derrota a Eox en 2:30 o menos."},
    {"Mineral sudorífico", "Consigue la Aquanina."},
    {"Pulso de grúa", "Saca un tesoro del mar sin dañar la grúa."},
    {"Exploramundos", "Descubre todas las islas desconocidas."},
    {"Rueda, rueda, rueda", "Termina el Súper eslalon Goron en 30 segundos o menos."},
    {"Hasta los dientes", "Consigue todas las mejoras de bombas, bombuchus y carcaj."},
    {"Rompecorazones", "Reúne los trece contenedores de corazón."},
    {"Segunda intención", "Da 90 golpes seguidos en el entrenamiento sin que te toquen."},
    {"Puerto de acción", "Logra 2640 puntos en el minijuego del cañón."},
    {"Pesca de renombre", "Pesca las cinco especies principales."},
    {"Sobre el vendaval", "Encuentra las seis ranas doradas."},
    {"Doble heroísmo", "Da más de 200 golpes en el entrenamiento."},
    {"Puntería fina", "Logra una racha de 25 o más en la galería de tiro."},
    {"Exorcismo a fondo", "Logra 2000 puntos o más en la galería de tiro."},
    {"Ars bellica", "Consigue el Esgrimidorium."},
    {"Cazaespectros", "Forja la Espada del Más Allá."},
    {"La virtud del equilibrio", "Sube al nivel 2 los poderes de todos los espíritus."},
    {"Camino impecable", "Completa el Templo del Rey del Mar con 25:00 en el Reloj Espectral."},
    {"Voluntad a prueba", "Completa el Templo del Rey del Mar en 5:30 sin recargar arena."},
    {"Matasanguijuelas", "Bellum, fase 1: que tu vida no baje tres corazones del máximo."},
    {"El Barón Verde", "Bellum, fase 2: que no dañen tu barco más de seis veces."},
    {"Defensa de los mares", "Bellum, fase final: pierde menos de 3 corazones, sin espíritus."},
    {"Un deseo de libertad", "Libra al mundo del Rey del Mar de la influencia de Bellum."},
};

}  // namespace ph
