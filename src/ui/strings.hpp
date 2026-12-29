// The menus' words, in English and Spanish.
#pragma once

#include "../core/common/types.hpp"

namespace cave {

// (id, English, Spanish)
#define CAVE_STRINGS(X)                                                                                                        \
    X(Games, "Games", "Juegos")                                                                                                \
    X(Paused, "Paused", "Pausa")                                                                                               \
    X(Settings, "Settings", "Ajustes")                                                                                         \
    X(Controls, "Controls", "Controles")                                                                                       \
    X(Play, "Play", "Jugar")                                                                                                   \
    X(Select, "Select", "Elegir")                                                                                              \
    X(Back, "Back", "Volver")                                                                                                  \
    X(Change, "Change", "Cambiar")                                                                                             \
    X(CopyUsb, "Copy from USB", "Copiar del USB")                                                                              \
    X(Rescan, "Rescan", "Buscar de nuevo")                                                                                     \
    X(Resume, "Resume game", "Continuar")                                                                                      \
    X(SaveState, "Save state", "Guardar partida")                                                                              \
    X(LoadState, "Load state", "Cargar partida")                                                                               \
    X(ResetGame, "Restart game", "Reiniciar juego")                                                                            \
    X(ExitGame, "Exit to game list", "Salir a la lista de juegos")                                                             \
    X(PressAgain, "press again to confirm", "pulsa otra vez para confirmar")                                                   \
    X(NothingSaved, "nothing saved yet", "no hay nada guardado")                                                               \
    X(NotSupported, "not supported yet", "no compatible todavía")                                                              \
    X(Unknown, "not recognised", "no reconocido")                                                                              \
    X(NoGames, "No games found", "No se encontraron juegos")                                                                   \
    X(NoGames1, "1. Copy your .zip ROM sets to a USB drive (its root or a \"roms\" folder)",                                  \
      "1. Copia tus ROMs en .zip a un USB (en la raíz o en una carpeta \"roms\")")                                            \
    X(NoGames2, "2. Plug the drive into the console", "2. Conecta el USB a la consola")                                        \
    X(NoGames3, "3. Copy them to the console, or rescan to play from the drive",                                              \
      "3. Cópialos a la consola, o busca de nuevo para jugar desde el USB")                                                   \
    X(Language, "Language", "Idioma")                                                                                          \
    X(Auto, "Automatic", "Automático")                                                                                         \
    X(Rotation, "Picture rotation", "Rotación de la imagen")                                                                   \
    X(Size, "Picture size", "Tamaño de la imagen")                                                                             \
    X(SizeSharp, "Sharp (whole pixels)", "Nítido (píxeles exactos)")                                                           \
    X(SizeFill, "Fill the screen's height", "Llenar el alto de la pantalla")                                                   \
    X(Scanlines, "Scanlines", "Líneas de barrido")                                                                             \
    X(Timing, "Slowdown (CV1000 games)", "Ralentización (juegos CV1000)")                                                      \
    X(TimingFast, "Less than the board (fast)", "Menor que la placa (rápido)")                                                 \
    X(TimingLight, "Close to the board (heavy)", "Parecida a la placa (pesado)")                                               \
    X(TimingExact, "As the board (too slow)", "Como la placa (muy lento)")                                                     \
    X(AutoFire, "Auto-fire speed", "Velocidad del autodisparo")                                                                \
    X(PerSecond, "shots a second", "disparos por segundo")                                                                     \
    X(Stick, "Left stick moves", "El stick izquierdo mueve")                                                                   \
    X(DeadZone, "Stick dead zone", "Zona muerta del stick")                                                                    \
    X(CopyLogs, "Copy logs to USB", "Copiar registros al USB")                                                                 \
    X(On, "On", "Sí")                                                                                                          \
    X(Off, "Off", "No")                                                                                                        \
    X(Shot, "Shot (A)", "Disparo (A)")                                                                                         \
    X(Bomb, "Bomb (B)", "Bomba (B)")                                                                                           \
    X(ButtonC, "Button C", "Botón C")                                                                                          \
    X(AutoShot, "Auto-fire shot", "Autodisparo")                                                                               \
    X(Coin, "Insert coin", "Insertar moneda")                                                                                  \
    X(Start, "Start", "Start")                                                                                                 \
    X(QuickSave, "Quick save (hold)", "Guardado rápido (mantener)")                                                            \
    X(QuickLoad, "Quick load", "Carga rápida")                                                                                 \
    X(Defaults, "Restore default controls", "Restaurar controles por defecto")                                                 \
    X(PressButton, "Press the button for:", "Pulsa el botón para:")                                                            \
    X(TouchCancels, "Touch pad: cancel", "Panel táctil: cancelar")                                                             \
    X(Held, "Being pressed now:", "Pulsado ahora:")                                                                            \
    X(MenuHint, "In a game, the touch pad (or L3 + R3) opens the menu",                                                        \
      "En el juego, el panel táctil (o L3 + R3) abre el menú")                                                                \
    X(Loading, "Loading", "Cargando")                                                                                          \
    X(Copying, "Copying from USB", "Copiando del USB")                                                                         \
    X(Copied, "games copied", "juegos copiados")                                                                               \
    X(NothingToCopy, "No .zip files found on a USB drive", "No hay archivos .zip en ningún USB")                               \
    X(Found, "games found", "juegos encontrados")                                                                              \
    X(Saving, "Saving", "Guardando")                                                                                           \
    X(Saved, "State saved", "Partida guardada")                                                                                \
    X(QuickSaved, "Quick save done", "Guardado rápido hecho")                                                                  \
    X(Loaded, "State loaded", "Partida cargada")                                                                               \
    X(SaveFailed, "The state could not be saved", "No se pudo guardar la partida")                                             \
    X(LoadFailed, "The state could not be loaded", "No se pudo cargar la partida")                                             \
    X(LogsCopied, "Logs copied to the USB drive", "Registros copiados al USB")                                                 \
    X(NoDrive, "No USB drive found", "No se encontró ningún USB")                                                              \
    X(BadZip, "The .zip file could not be read", "No se pudo leer el archivo .zip")                                            \
    X(UnknownSet, "This ROM set is not recognised", "No se reconoce este juego")                                               \
    X(BadSet, "The ROM set is incomplete or not supported yet", "Al juego le faltan archivos o aún no es compatible")          \
    X(NoSandbox, "Could not get access to the console's files: GoldHEN is needed",                                            \
      "No se pudo acceder a los archivos de la consola: hace falta GoldHEN")

enum class Str : u16 {
#define X(id, en, es) id,
    CAVE_STRINGS(X)
#undef X
    Count
};

inline const char* tr(bool spanish, Str s) {
    static constexpr const char* kText[][2] = {
#define X(id, en, es) {en, es},
        CAVE_STRINGS(X)
#undef X
    };
    return kText[static_cast<std::size_t>(s)][spanish ? 1 : 0];
}

} // namespace cave
