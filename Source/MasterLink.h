// MASTER LINK: receptor común de los plugins Blackpanda. C++17 sin JUCE. Protocolo en MasterLink/PROTOCOLO.md.
// Original en MasterLink/receptor; los plugins llevan una copia idéntica.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace masterlink
{
inline constexpr int protocolVersion = 1, firstPort = 47800, numPorts = 16;

/** La escala de Live. `mask`: 12 bits relativos a la tónica. */
struct Key
{
    bool received = false, scaleMode = false;
    int root = 0, mask = 0;
};

/** Acordes y bombo de las pistas MIDI elegidas en el dispositivo. */
enum class Source { Chords, Kick };

struct Event
{
    double beat = 0.0;               // en pulsos del dibujo; `Moment` ya da distancias en la canción
    int mask = 0, root = -1, bass = -1; // acordes: 12 bits absolutos (0 = sin acorde) y raíz (-1 = no reconocida)
    int velocity = 0;                // bombo
    char name[24] = {};              // acordes, UTF-8
};

/** Lo que hay alrededor de un pulso de la canción. */
struct Moment
{
    bool busy = false;               // se estaba actualizando: usa lo anterior
    bool hasNow = false, hasNext = false;
    Event now, next;
    double since = 0.0, until = 0.0; // pulsos desde `now` y hasta `next`
};

/** El clip seleccionado en Live. Posiciones en segundos del archivo; bpm 0 si no tiene warp. */
struct Clip
{
    enum class Kind { None, Audio, Midi } kind = Kind::None;
    std::string name, path; // `path` vacío si no se encuentra el archivo
    bool warped = false;
    double start = 0.0, end = 0.0, bpm = 0.0, semitones = 0.0;
};

/** Max borra las barras invertidas de las rutas de Windows ("C:UsersAnavoz.wav"). Las recupera buscando las carpetas que
    encajan; vacío si el archivo no aparece. Lee el disco: nunca desde el hilo de audio. Una ruta con barras vuelve igual. */
std::string restorePath (const std::string& received);

struct Note { int pitch = 60; double start = 0.0, length = 1.0; int velocity = 100; }; // en pulsos

/** Respuesta del dispositivo a la última orden. `error` es para enseñarlo. */
struct Answer { int ticket = 0; bool ok = false; std::string error; };

struct Section { std::string name; double beat = -1.0; };

struct Info
{
    std::string scaleName, tuningName, songName, songPath, sceneName;
    double a4 = 440.0;
    int scene = -1;
    std::vector<Section> locators, scenes;
    std::string chordTrack, kickTrack;
    Clip clip;
    Answer answer;
};

class Receiver
{
public:
    /** El receptor de este plugin: uno por DLL, compartido por sus instancias. Se cierra con la última. */
    static std::shared_ptr<Receiver> shared();

    Receiver();
    ~Receiver();
    Receiver (const Receiver&) = delete;
    Receiver& operator= (const Receiver&) = delete;

    //== Cualquier hilo, también el de audio: ni bloquea ni reserva.
    Key key() const noexcept;
    /** Hay un MASTER LINK enviando (última señal hace menos de 3 s). */
    bool alive() const noexcept;
    /** `beat`: el PPQ del host (más la antelación que se quiera). */
    Moment at (Source, double beat) const noexcept;

    //== Nunca desde el audio.
    Info info() const;
    int port() const noexcept { return boundPort; }      // 0: no quedaba ninguno libre

    //== Escribir en Live. Solo cuando el usuario pulse un botón. Devuelven el número de la orden (0: no hay dispositivo);
    //   la respuesta llega en info().answer. Live lo deja en su historial de deshacer.
    int setKey (int root, int mask);
    /** Pista MIDI nueva, al final: a ella irá el siguiente createClip, si se pide después de su respuesta. */
    int createTrack (const std::string& name);
    /** Clip MIDI nuevo en la pista MIDI seleccionada o, si no lo es, en una nueva. Nunca pisa un clip. */
    int createClip (const std::string& name, double beats, const std::vector<Note>&);
    /** Solo con la canción parada. */
    int addLocator (double beat, const std::string& name);

    /** Un paquete OSC. Público para las pruebas; devuelve true si era un mensaje válido. */
    bool handle (const char* data, size_t size);

private:
    struct Pending { int revision = -1, total = 0, id = 0; std::vector<Section> items; std::vector<bool> have; int count = 0; };
    /** El dibujo se repite entre `from` y `to` (si to > from). `anchor`: pulso de la canción en que cae su 0. */
    struct Pattern { std::vector<Event> events; double anchor = 0.0, from = 0.0, to = 0.0; };
    struct Incoming { int revision = -1, total = 0, id = 0; std::vector<Event> events; std::vector<bool> have; int count = 0; };
    void run();
    int command (const std::string& address, const std::vector<std::string>& packets, int ticket);

    std::atomic<uint32_t> packedKey { 0 };
    std::atomic<long long> lastHeard { -1 };
    mutable std::mutex lock;
    Info current;
    std::string receivedPath, realPath;                  // la última ruta recuperada (solo el hilo de red)
    Pending pending[2];
    Incoming incoming[2];
    mutable std::mutex patternLock;                      // solo para cambiar `patterns`: el audio lo intenta y sigue
    Pattern patterns[2];
    int patternRevision[2] = { -1, -1 }, patternId[2] = {};
    int deviceId = 0, devicePort = 0;
    std::atomic<int> tickets { 0 };

    std::intptr_t socketHandle = -1;
    int boundPort = 0;
    bool started = false;
    std::atomic<bool> stopping { false };
    std::thread thread;
};
}
