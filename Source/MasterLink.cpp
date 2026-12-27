#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <winsock2.h>
 #include <ws2tcpip.h>
 #pragma comment (lib, "ws2_32.lib")
#else
 #include <arpa/inet.h>
 #include <netinet/in.h>
 #include <sys/socket.h>
 #include <sys/time.h>
 #include <unistd.h>
#endif

#include "MasterLink.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#ifdef _WIN32
 #include <filesystem>
#endif
#include <random>

namespace masterlink
{
namespace
{
constexpr int maxSections = 1024, maxEvents = 20000, notesPerPacket = 40;

long long nowMs() noexcept
{
    return std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Arg { char type = 0; double number = 0.0; std::string text; };

/** Lector de un mensaje OSC. Todo lo que no cuadre con el tamaño recibido se rechaza. */
struct Reader
{
    const char* p;
    size_t left;

    bool string (std::string& out)
    {
        const void* end = std::memchr (p, 0, left);
        if (end == nullptr)
            return false;
        const size_t length = (size_t) (static_cast<const char*> (end) - p), padded = (length + 4) & ~(size_t) 3;
        if (padded > left)
            return false;
        out.assign (p, length);
        p += padded;
        left -= padded;
        return true;
    }
    template <typename Bits, typename Value>
    bool number (double& out)
    {
        if (left < sizeof (Bits))
            return false;
        Bits bits = 0;
        for (size_t i = 0; i < sizeof (Bits); ++i)
            bits = (Bits) ((bits << 8) | (unsigned char) p[i]);
        Value value;
        std::memcpy (&value, &bits, sizeof value);
        out = (double) value;
        p += sizeof (Bits);
        left -= sizeof (Bits);
        return std::isfinite (out);
    }
};

bool parse (const char* data, size_t size, std::string& address, std::vector<Arg>& args)
{
    Reader r { data, size };
    std::string types;
    if (! r.string (address) || ! r.string (types) || types.empty() || types[0] != ',')
        return false;
    for (size_t i = 1; i < types.size(); ++i)
    {
        Arg a;
        a.type = types[i];
        bool ok = false;
        switch (a.type)
        {
            case 'i': ok = r.number<uint32_t, int32_t> (a.number); break;
            case 'f': ok = r.number<uint32_t, float> (a.number); break;
            case 'h': ok = r.number<uint64_t, int64_t> (a.number); break;
            case 'd': ok = r.number<uint64_t, double> (a.number); break;
            case 's':
            case 'S': ok = r.string (a.text); break;
            default: break;
        }
        if (! ok)
            return false;
        args.push_back (std::move (a));
    }
    return true;
}

/** Entero dentro de [lo, hi]. */
bool integer (const std::vector<Arg>& a, size_t i, int lo, int hi, int& out)
{
    if (i >= a.size() || a[i].type == 's' || a[i].type == 'S' || a[i].number < lo || a[i].number > hi)
        return false;
    out = (int) a[i].number;
    return true;
}

/** Un nombre: Max manda como número el que solo tiene cifras (una escena llamada «2»). */
std::string textOf (const Arg& a)
{
    if (a.type == 's' || a.type == 'S')
        return a.text;
    if (a.number == std::floor (a.number) && std::abs (a.number) < 1.0e15)
        return std::to_string ((long long) a.number);
    auto s = std::to_string (a.number);
    s.erase (s.find_last_not_of ('0') + 1);
    return s;
}

/** Escritor de un mensaje OSC. */
struct Writer
{
    std::string types = ",", data;
    static void pad (std::string& s) { s.append (4 - s.size() % 4, '\0'); }
    void bits (uint32_t b) { for (int i = 24; i >= 0; i -= 8) data += (char) (b >> i); }
    Writer& add (int v) { types += 'i'; bits ((uint32_t) v); return *this; }
    Writer& add (double v)
    {
        const float f = (float) v;
        uint32_t b;
        std::memcpy (&b, &f, sizeof b);
        types += 'f';
        bits (b);
        return *this;
    }
    Writer& add (const std::string& v)
    {
        auto s = v.substr (0, v.find ('\0'));
        pad (s);
        types += 's';
        data += s;
        return *this;
    }
    std::string message (std::string address) const
    {
        auto t = types;
        pad (address);
        pad (t);
        return address + t + data;
    }
};

bool isText (const Arg& a) { return a.type == 's' || a.type == 'S'; }

#ifdef _WIN32
using Socket = SOCKET;
void close (Socket s) { ::closesocket (s); }
#else
using Socket = int;
void close (Socket s) { ::close (s); }
#endif
bool valid (Socket s)
{
   #ifdef _WIN32
    return s != INVALID_SOCKET;
   #else
    return s >= 0;
   #endif
}
}

std::shared_ptr<Receiver> Receiver::shared()
{
    static std::mutex m;
    static std::weak_ptr<Receiver> existing;
    const std::lock_guard<std::mutex> guard (m);
    auto r = existing.lock();
    if (r == nullptr)
    {
        r = std::make_shared<Receiver>();
        existing = r;
    }
    return r;
}

Receiver::Receiver()
{
    tickets = (int) (std::random_device {}() & 0x3fffffffu); // para que dos plugins no usen el mismo número de orden
   #ifdef _WIN32
    WSADATA data;
    started = WSAStartup (MAKEWORD (2, 2), &data) == 0;
    if (! started)
        return;
   #endif
    for (int port = firstPort; port < firstPort + numPorts && boundPort == 0; ++port)
    {
        const Socket s = ::socket (AF_INET, SOCK_DGRAM, 0);
        if (! valid (s))
            break;
       #ifdef _WIN32
        // Sin esto, otro programa con SO_REUSEADDR podría quedarse con los paquetes.
        BOOL exclusive = TRUE;
        ::setsockopt (s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*> (&exclusive), sizeof exclusive);
        DWORD wait = 100;
       #else
        timeval wait { 0, 100000 };
       #endif
        ::setsockopt (s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*> (&wait), sizeof wait);
        sockaddr_in a {};
        a.sin_family = AF_INET;
        a.sin_port = htons ((unsigned short) port);
        a.sin_addr.s_addr = htonl (INADDR_LOOPBACK);
        if (::bind (s, reinterpret_cast<const sockaddr*> (&a), sizeof a) == 0)
        {
            socketHandle = (std::intptr_t) s;
            boundPort = port;
        }
        else
            close (s);
    }
    if (boundPort != 0)
        thread = std::thread ([this] { run(); });
}

Receiver::~Receiver()
{
    stopping = true;
    if (thread.joinable())
        thread.join();
    if (boundPort != 0)
        close ((Socket) socketHandle);
   #ifdef _WIN32
    if (started)
        WSACleanup();
   #endif
}

void Receiver::run()
{
    std::vector<char> buffer (65536);
    while (! stopping.load())
    {
        const auto n = ::recv ((Socket) socketHandle, buffer.data(), (int) buffer.size(), 0);
        if (n > 0)
            handle (buffer.data(), (size_t) n);
        else if (n < 0)
        {
           #ifdef _WIN32
            const bool waiting = WSAGetLastError() == WSAETIMEDOUT;
           #else
            const bool waiting = errno == EAGAIN || errno == EWOULDBLOCK;
           #endif
            if (! waiting) // un error que se repite no debe ocupar un núcleo
                std::this_thread::sleep_for (std::chrono::milliseconds (50));
        }
    }
}

Key Receiver::key() const noexcept
{
    const auto k = packedKey.load (std::memory_order_relaxed);
    return { (k & 1u) != 0, (k & 2u) != 0, (int) ((k >> 4) & 15u), (int) ((k >> 8) & 0xfffu) };
}

bool Receiver::alive() const noexcept
{
    const auto t = lastHeard.load (std::memory_order_relaxed);
    return t >= 0 && nowMs() - t < 3000;
}

Moment Receiver::at (Source source, double beat) const noexcept
{
    Moment m;
    const std::unique_lock<std::mutex> guard (patternLock, std::try_to_lock);
    if (! guard.owns_lock())
    {
        m.busy = true;
        return m;
    }
    const auto& p = patterns[(int) source];
    const auto& e = p.events;
    if (e.empty() || ! std::isfinite (beat))
        return m;
    const double length = p.to - p.from;
    const bool loops = length > 0.0;
    double x = beat - p.anchor;
    const bool wrapped = loops && x >= p.to;
    if (wrapped)
        x = p.from + std::fmod (x - p.from, length);
    const auto by = [] (double v, const Event& ev) { return v < ev.beat; };
    const auto next = std::upper_bound (e.begin(), e.end(), x + 1.0e-4, by);
    // En las vueltas siguientes ya no cuenta lo que hay antes del bucle (la entrada del clip).
    if (next != e.begin() && ! (wrapped && (next - 1)->beat < p.from - 1.0e-4))
    {
        m.hasNow = true;
        m.now = *(next - 1);
        m.since = std::max (0.0, x - m.now.beat);
    }
    else if (loops && e.back().beat >= p.from)
    {
        m.hasNow = true;
        m.now = e.back();
        m.since = x + length - m.now.beat;
    }
    if (next != e.end())
    {
        m.hasNext = true;
        m.next = *next;
        m.until = m.next.beat - x;
    }
    else if (loops)
    {
        const auto first = std::lower_bound (e.begin(), e.end(), p.from - 1.0e-4, [] (const Event& ev, double v) { return ev.beat < v; });
        if (first != e.end())
        {
            m.hasNext = true;
            m.next = *first;
            m.until = m.next.beat + length - x;
        }
    }
    return m;
}

int Receiver::command (const std::string& address, const std::vector<std::string>& packets, int ticket)
{
    // Cada paquete llega sin cabecera: aquí se le pone el id del dispositivo, que es lo que lo autoriza.
    int id = 0, port = 0;
    {
        const std::lock_guard<std::mutex> guard (lock);
        id = deviceId;
        port = devicePort;
    }
    if (! alive() || port == 0 || boundPort == 0)
        return 0;
    Writer head;
    head.add (protocolVersion).add (id).add (ticket);
    sockaddr_in to {};
    to.sin_family = AF_INET;
    to.sin_port = htons ((unsigned short) port);
    to.sin_addr.s_addr = htonl (INADDR_LOOPBACK);
    for (const auto& body : packets)
    {
        // `body`: tipos, un cero y los datos.
        const auto cut = body.find ('\0');
        Writer w = head;
        w.types += body.substr (0, cut);
        w.data += body.substr (cut + 1);
        const auto bytes = w.message (address);
        if (::sendto ((Socket) socketHandle, bytes.data(), (int) bytes.size(), 0, reinterpret_cast<const sockaddr*> (&to), sizeof to) != (int) bytes.size())
            return 0;
    }
    return ticket;
}

namespace
{
std::string body (const Writer& w) { return w.types.substr (1) + '\0' + w.data; }
}

int Receiver::setKey (int root, int mask)
{
    return command ("/ml/do/key", { body (Writer().add (root).add (mask)) }, ++tickets);
}

int Receiver::addLocator (double beat, const std::string& name)
{
    return command ("/ml/do/locator", { body (Writer().add (beat).add (name)) }, ++tickets);
}

int Receiver::createTrack (const std::string& name)
{
    return command ("/ml/do/track", { body (Writer().add (name)) }, ++tickets);
}

int Receiver::createClip (const std::string& name, double beats, const std::vector<Note>& notes)
{
    std::vector<std::string> packets;
    for (size_t i = 0; i < notes.size(); i += notesPerPacket)
    {
        Writer w;
        w.add (name).add (beats).add ((int) notes.size()).add ((int) i);
        for (size_t k = i; k < std::min (notes.size(), i + notesPerPacket); ++k)
            w.add (notes[k].pitch).add (notes[k].start).add (notes[k].length).add (notes[k].velocity);
        packets.push_back (body (w));
    }
    return packets.empty() ? 0 : command ("/ml/do/clip", packets, ++tickets);
}

#ifdef _WIN32
namespace
{
/** Busca bajo `folder` un archivo cuya ruta, sin barras, sea `rest`. */
bool findFile (const std::filesystem::path& folder, const std::wstring& rest, int depth, std::filesystem::path& found)
{
    std::error_code error;
    if (std::filesystem::is_regular_file (folder / rest, error))
    {
        found = folder / rest;
        return true;
    }
    if (depth <= 0)
        return false;
    std::vector<std::wstring> names;
    for (std::filesystem::directory_iterator i (folder, std::filesystem::directory_options::skip_permission_denied, error), end; ! error && i != end; i.increment (error))
    {
        auto name = i->path().filename().wstring();
        std::error_code ignored;
        if (name.size() < rest.size() && rest.compare (0, name.size(), name) == 0 && i->is_directory (ignored))
            names.push_back (std::move (name));
    }
    std::sort (names.begin(), names.end(), [] (const auto& x, const auto& y) { return x.size() > y.size(); });
    for (const auto& name : names)
        if (findFile (folder / name, rest.substr (name.size()), depth - 1, found))
            return true;
    return false;
}
}
#endif

std::string restorePath (const std::string& received)
{
   #ifdef _WIN32
    if (received.find_first_of ("/\\") != std::string::npos || received.size() < 3 || received[1] != ':')
        return received.find_first_of ("/\\") != std::string::npos ? received : std::string();
    try
    {
        const auto whole = std::filesystem::u8path (received).wstring();
        std::filesystem::path found;
        if (findFile (std::filesystem::path (whole.substr (0, 2) + L"\\"), whole.substr (2), 40, found))
        {
            const auto text = found.u8string(); // en C++20 es de char8_t
            return std::string (reinterpret_cast<const char*> (text.data()), text.size());
        }
    }
    catch (const std::exception&) {} // texto que no es UTF-8, o una unidad que desaparece
    return {};
   #else
    return received;
   #endif
}

Info Receiver::info() const
{
    const std::lock_guard<std::mutex> guard (lock);
    return current;
}

bool Receiver::handle (const char* data, size_t size)
{
    std::string address;
    std::vector<Arg> a;
    int version = 0;
    if (! parse (data, size, address, a) || address.compare (0, 4, "/ml/") != 0 || a.size() < 2
        || ! integer (a, 0, 1, 1000, version) || version != protocolVersion || a[1].type == 's')
        return false;
    const int id = (int) (long long) std::fmod (a[1].number, 2147483647.0);

    if (address == "/ml/clip" && a.size() > 4 && textOf (a[4]) != receivedPath) // el disco, antes de tomar el cerrojo
    {
        receivedPath = textOf (a[4]);
        realPath = restorePath (receivedPath);
    }

    const std::lock_guard<std::mutex> guard (lock);
    if (address == "/ml/key")
    {
        int mode = 0, root = 0, mask = 0;
        if (! integer (a, 2, 0, 1, mode) || ! integer (a, 3, 0, 11, root) || ! integer (a, 4, 1, 4095, mask) || (mask & 1) == 0)
            return false;
        packedKey.store (1u | (mode != 0 ? 2u : 0u) | ((uint32_t) root << 4) | ((uint32_t) mask << 8), std::memory_order_relaxed);
        current.scaleName = a.size() > 5 ? textOf (a[5]) : std::string();
    }
    else if (address == "/ml/tuning")
    {
        if (a.size() < 4 || a[2].type == 's' || a[2].number < 0.0 || a[2].number > 2000.0)
            return false;
        current.a4 = a[2].number;
        current.tuningName = textOf (a[3]);
    }
    else if (address == "/ml/song")
    {
        if (a.size() < 4)
            return false;
        current.songName = textOf (a[2]);
        current.songPath = textOf (a[3]);
    }
    else if (address == "/ml/scene")
    {
        int index = -1;
        if (a.size() < 4 || ! integer (a, 2, -1, 100000, index))
            return false;
        current.scene = index;
        current.sceneName = index < 0 ? std::string() : textOf (a[3]);
    }
    else if (address == "/ml/sections")
    {
        int revision = 0, kind = 0, total = 0, first = 0;
        if (! integer (a, 2, 0, 2147483647, revision) || ! integer (a, 3, 0, 1, kind) || ! integer (a, 4, 0, maxSections, total)
            || ! integer (a, 5, 0, maxSections, first) || (a.size() - 6) % 2 != 0 || (size_t) first + (a.size() - 6) / 2 > (size_t) total)
            return false;
        auto& p = pending[kind];
        if (p.revision != revision || p.total != total || p.id != id)
        {
            p = {};
            p.revision = revision;
            p.total = total;
            p.id = id;
            p.items.resize ((size_t) total);
            p.have.assign ((size_t) total, false);
        }
        for (size_t i = 6, n = (size_t) first; i < a.size(); i += 2, ++n)
        {
            p.items[n] = { textOf (a[i + 1]), a[i].number };
            if (! p.have[n])
            {
                p.have[n] = true;
                ++p.count;
            }
        }
        if (p.count == total)
            (kind == 0 ? current.locators : current.scenes) = p.items;
    }
    else if (address == "/ml/hello")
    {
        int port = 0;
        if (! integer (a, 2, 1024, 65535, port))
            return false;
        deviceId = id;
        devicePort = port;
    }
    else if (address == "/ml/clip")
    {
        int kind = 0, warped = 0;
        if (a.size() < 10 || ! integer (a, 2, 0, 2, kind) || ! integer (a, 5, 0, 1, warped))
            return false;
        for (size_t i = 6; i < 10; ++i)
            if (isText (a[i]))
                return false;
        current.clip = { (Clip::Kind) kind, textOf (a[3]), realPath, warped != 0, a[6].number, a[7].number, a[8].number, a[9].number };
    }
    else if (address == "/ml/done")
    {
        int ticket = 0, ok = 0;
        if (a.size() < 5 || ! integer (a, 2, 1, 2147483647, ticket) || ! integer (a, 3, 0, 1, ok))
            return false;
        current.answer = { ticket, ok != 0, textOf (a[4]) };
    }
    else if (address == "/ml/pattern")
    {
        int revision = 0, kind = 0, total = 0, first = 0;
        if (! integer (a, 2, 0, 2147483647, revision) || ! integer (a, 3, 0, 1, kind) || ! integer (a, 4, 0, maxEvents, total) || ! integer (a, 5, 0, maxEvents, first))
            return false;
        const size_t fields = kind == 0 ? 5 : 2, count = (a.size() - 6) / fields;
        if ((a.size() - 6) % fields != 0 || (size_t) first + count > (size_t) total)
            return false;
        std::vector<Event> events (count);
        for (size_t n = 0, i = 6; n < count; ++n, i += fields)
        {
            auto& e = events[n];
            if (isText (a[i]))
                return false;
            e.beat = a[i].number;
            if (kind == 1)
            {
                if (! integer (a, i + 1, 0, 127, e.velocity))
                    return false;
                continue;
            }
            if (! integer (a, i + 1, 0, 4095, e.mask) || ! integer (a, i + 2, -1, 11, e.root) || ! integer (a, i + 3, -1, 11, e.bass))
                return false;
            const auto name = textOf (a[i + 4]);
            std::memcpy (e.name, name.data(), std::min (name.size(), sizeof e.name - 1));
        }
        auto& p = incoming[kind];
        if (p.revision != revision || p.total != total || p.id != id)
        {
            p = {};
            p.revision = revision;
            p.total = total;
            p.id = id;
            p.events.resize ((size_t) total);
            p.have.assign ((size_t) total, false);
        }
        for (size_t n = 0; n < count; ++n)
        {
            const size_t k = (size_t) first + n;
            p.events[k] = events[n];
            if (! p.have[k])
            {
                p.have[k] = true;
                ++p.count;
            }
        }
    }
    else if (address == "/ml/play")
    {
        int kind = 0, revision = 0;
        if (a.size() < 8 || ! integer (a, 2, 0, 1, kind) || ! integer (a, 3, 0, 2147483647, revision) || isText (a[4]) || isText (a[5]) || isText (a[6]))
            return false;
        const auto& in = incoming[kind];
        const bool same = patternRevision[kind] == revision && patternId[kind] == id;
        if (same || (in.revision == revision && in.id == id && in.count == in.total)) // si no, sigue el anterior hasta tenerlo entero
        {
            Pattern next;
            if (! same)
            {
                next.events = in.events;
                std::stable_sort (next.events.begin(), next.events.end(), [] (const Event& x, const Event& y) { return x.beat < y.beat; });
            }
            next.anchor = a[4].number;
            next.from = a[5].number;
            next.to = a[6].number;
            {
                const std::lock_guard<std::mutex> swapping (patternLock);
                auto& p = patterns[kind];
                if (! same)
                    p.events.swap (next.events); // la memoria vieja se libera ya sin el cerrojo
                p.anchor = next.anchor;
                p.from = next.from;
                p.to = next.to;
            }
            patternRevision[kind] = revision;
            patternId[kind] = id;
        }
        (kind == 0 ? current.chordTrack : current.kickTrack) = textOf (a[7]);
    }
    else
        return false;
    lastHeard.store (nowMs(), std::memory_order_relaxed);
    return true;
}
}
