#include "PatternPresets.h"
#include <cmath>

namespace PatternPresets
{
namespace
{
//==============================================================================
// STEP FX: a lane is its effect, its Ritmo, its steps (as many as given: that is its Longitud), and its Profundidad
// and Deslizar.
enum { R1, R2, R4, R8, R8T, R16, R16T, R32 };       // the lane's Ritmo, in StepFx::rateName's order

struct LaneSpec
{
    int target, rate;
    std::vector<float> v;
    float glide = 0.0f, depth = 1.0f;
};

StepFx::Pattern fx (std::initializer_list<LaneSpec> lanes)
{
    StepFx::Pattern p;
    int k = 0;
    for (const auto& s : lanes)
    {
        auto& l = p.lane[(size_t) k++];
        l.target = s.target;
        l.rate = s.rate;
        l.length = juce::jlimit (1, StepFx::maxSteps, (int) s.v.size());
        // as saved with the project (3 decimals): the preset is found again in what was saved
        const auto saved = [] (float x) { return juce::String (juce::jlimit (0.0f, 1.0f, x), 3).getFloatValue(); };
        l.depth = saved (s.depth);
        l.glide = saved (s.glide);
        for (int i = 0; i < StepFx::maxSteps; ++i)
            l.value[(size_t) i] = saved (s.v[(size_t) (i % l.length)]);
    }
    for (; k < StepFx::numLanes; ++k)
    {
        auto& l = p.lane[(size_t) k];
        l = StepFx::Lane();
        l.target = StepFx::Off;
        p.neutralise (k);
    }
    return p;
}

// x: open, .: closed, o: a third, -: two thirds (Volumen); for the sends, x: full, o: a third, -: two thirds.
std::vector<float> gate (const char* s)
{
    std::vector<float> v;
    for (; *s != 0; ++s)
        if (*s != ' ')
            v.push_back (*s == 'x' ? 1.0f : *s == 'o' ? 0.35f : *s == '-' ? 0.65f : 0.0f);
    return v;
}

float cut (float hz) { return std::log (hz / 20.0f) / std::log (1000.0f); }         // a filter step at hz
float st (int semitones) { return 0.5f + (float) semitones / 24.0f; }               // a Tono step
float pan (float p) { return 0.5f + 0.5f * p; }                                      // -1 left .. 1 right

std::vector<float> cuts (std::initializer_list<float> hz)
{
    std::vector<float> v;
    for (const float f : hz)
        v.push_back (cut (f));
    return v;
}
std::vector<float> semis (std::initializer_list<int> s)
{
    std::vector<float> v;
    for (const int x : s)
        v.push_back (st (x));
    return v;
}
std::vector<float> pans (std::initializer_list<float> s)
{
    std::vector<float> v;
    for (const float x : s)
        v.push_back (pan (x));
    return v;
}
std::vector<float> ramp (int n, float from, float to)
{
    std::vector<float> v;
    for (int i = 0; i < n; ++i)
        v.push_back (from + (to - from) * (float) i / (float) juce::jmax (1, n - 1));
    return v;
}
std::vector<float> wave (int n, float centre, float amount, float turns = 1.0f)
{
    std::vector<float> v;
    for (int i = 0; i < n; ++i)
        v.push_back (centre + amount * std::sin (2.0f * 3.14159265f * turns * (float) i / (float) n));
    return v;
}

using namespace StepFx;

std::vector<FxPreset> makeStepFx()
{
    std::vector<FxPreset> list;
    const auto add = [&list] (const char* cat, const char* name, StepFx::Pattern p) { list.push_back ({ juce::String::fromUTF8 (name), juce::String::fromUTF8 (cat), p }); };

    const char* ritmo = "Ritmo y percusión";
    add (ritmo, "Pulso de semicorcheas", fx ({ { Volume, R16, gate ("x.x.x.x.x.x.x.x.") } }));
    add (ritmo, "Galope", fx ({ { Volume, R16, gate ("x.xxx.xxx.xxx.xx") } }));
    add (ritmo, "Tresillo 3-3-2", fx ({ { Volume, R16, gate ("x..x..x.") } }));
    add (ritmo, "Clave son", fx ({ { Volume, R16, gate ("x..x..x...x.x...") } }));
    add (ritmo, "Acentos de caja", fx ({ { Volume, R16, { 1.0f, 0.35f, 0.6f, 0.35f, 0.9f, 0.35f, 0.6f, 0.5f } },
                                         { LowPass, R16, cuts ({ 14000, 2500, 5000, 2500 }) } }));
    add (ritmo, "Shuffle en tresillos", fx ({ { Volume, R16T, gate ("x.xx.xx.xx.-") } }));
    add (ritmo, "Breakbeat", fx ({ { Volume, R16, gate ("x.x..xx.x.x..x.x") },
                                   { HighPass, R16, cuts ({ 20, 20, 20, 20, 400, 20, 20, 20, 20, 20, 20, 20, 400, 20, 20, 20 }) } }));
    add (ritmo, "Polirritmo 3 contra 4", fx ({ { Volume, R16, gate ("x-.") }, { LowPass, R16, cuts ({ 12000, 1800, 4000, 900 }) } }));

    const char* filtros = "Filtros";
    add (filtros, "Barrido lento", fx ({ { LowPass, R1, cuts ({ 300, 1500, 7000, 1500 }), 1.0f } }));
    add (filtros, "Subida de filtro", fx ({ { LowPass, R4, ramp (16, cut (150), cut (18000)), 1.0f } }));
    add (filtros, "Wah a corcheas", fx ({ { LowPass, R8, cuts ({ 450, 3200 }), 0.6f } }));
    add (filtros, "Escalera de filtro", fx ({ { LowPass, R16, cuts ({ 300, 600, 1200, 2400, 4800, 2400, 1200, 600 }) } }));
    add (filtros, "Paso alto que respira", fx ({ { HighPass, R2, cuts ({ 20, 600, 1600, 300 }), 0.8f } }));
    add (filtros, "Acid en pasos", fx ({ { LowPass, R16, cuts ({ 400, 400, 2500, 600, 400, 4000, 500, 1800, 400, 3000, 450, 600, 6000, 500, 900, 2200 }), 0.25f },
                                         { Drive, R16, gate ("o..o..o.o..o..o.") } }));
    add (filtros, "Banda que se mueve", fx ({ { LowPass, R8, cuts ({ 1200, 2500, 5000, 9000, 5000, 2500 }), 0.7f },
                                              { HighPass, R8, cuts ({ 150, 400, 900, 1600, 900 }), 0.7f } }));
    add (filtros, "Filtro en tresillos", fx ({ { LowPass, R8T, cuts ({ 8000, 2500, 700 }), 0.3f } }));

    const char* puerta = "Puerta y stutter";
    add (puerta, "Puerta trance", fx ({ { Volume, R16, gate ("x.xxx.x.x.xxx.x.") } }));
    add (puerta, "Stutter a fusas", fx ({ { Volume, R32, gate ("x.x.x.x.xxxxxxxxx.x.x.x.xxxxxxxx") } }));
    add (puerta, "Cortes de cinta", fx ({ { Volume, R16, { 1, 1, 1, 1, 1, 0.7f, 0.4f, 0.15f, 1, 1, 1, 1, 0.8f, 0.5f, 0.2f, 0.0f } } }));
    add (puerta, "Puerta en tresillos", fx ({ { Volume, R16T, gate ("xx.xx.x.xx..") } }));
    add (puerta, "Bombeo a negras", fx ({ { Volume, R16, { 0.1f, 0.45f, 0.8f, 1.0f }, 1.0f } }));
    add (puerta, "Bombeo a corcheas", fx ({ { Volume, R32, { 0.15f, 0.6f, 0.9f, 1.0f }, 0.8f } }));
    add (puerta, "Morse", fx ({ { Volume, R32, gate ("xxx.x.xxx...x.x.x.xxx...xxx.xxx.x...x..xxx.x.....") } }));
    add (puerta, "Stutter de octavas", fx ({ { Volume, R32, gate ("xx.xx.x.") }, { Pitch, R16, semis ({ 0, 0, 0, 12, 0, 0, 12, 12 }) } }));

    const char* estereo = "Movimiento estéreo";
    add (estereo, "Ping-pong a corcheas", fx ({ { Pan, R8, pans ({ -0.85f, 0.85f }) } }));
    add (estereo, "Paneo circular", fx ({ { Pan, R2, wave (8, 0.5f, 0.45f), 1.0f } }));
    add (estereo, "Paneo disperso", fx ({ { Pan, R16, pans ({ -0.7f, 0.3f, 0.9f, -0.2f, 0.6f, -0.9f, 0.1f, 0.7f, -0.5f, 0.8f, -0.3f, 0.0f }) } }));
    add (estereo, "Eco que rebota", fx ({ { Pan, R16, pans ({ -0.6f, 0.6f }) }, { DelaySend, R16, gate ("....-.......x...") } }));
    add (estereo, "Ancho que respira", fx ({ { Pan, R4, pans ({ -0.4f, 0.4f }), 1.0f }, { ReverbSend, R4, gate ("o.-.") , 1.0f } }));
    add (estereo, "Izquierda, centro, derecha", fx ({ { Pan, R8T, pans ({ -0.9f, 0.0f, 0.9f }) } }));

    const char* transicion = "Transición y glitch";
    add (transicion, "Subida de tensión", fx ({ { HighPass, R1, ramp (8, 0.0f, cut (2500)), 1.0f },
                                                { ReverbSend, R1, ramp (8, 0.0f, 0.8f), 1.0f },
                                                { Volume, R32, gate ("xxxxxxxx........xxxx....xxxx....xx..xx..xx..xx..x.x.x.x.x.x.x.x.") } }));
    add (transicion, "Bajada", fx ({ { LowPass, R2, ramp (8, cut (18000), cut (200)), 1.0f }, { Pitch, R4, semis ({ 0, 0, 0, 0, -1, -2, -3, -5, -7, -8, -10, -12 }) } }));
    add (transicion, "Glitch digital", fx ({ { Volume, R32, gate ("xx.x.xxx..x.xx.xxx.x..xxx.x.x..x") },
                                             { Pitch, R16, semis ({ 0, 12, 0, -12, 7, 0, 0, 12, -5, 0, 12, 0, 0, -12, 7, 12 }) },
                                             { Drive, R16, gate ("..x....o...x..o.") } }));
    add (transicion, "Parada de cinta", fx ({ { Pitch, R16, semis ({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, -2, -4, -7, -10, -12 }) },
                                              { Volume, R16, { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0.9f, 0.75f, 0.55f, 0.3f, 0.05f }, 0.5f } }));
    add (transicion, "Repetición de final", fx ({ { Volume, R32, gate ("xxxxxxxxxxxxxxxxxxxxxxxxx.x.x.x.") }, { DelaySend, R8, gate ("......xx") } }));
    add (transicion, "Saltos de octava", fx ({ { Pitch, R8, semis ({ 0, 12, 0, -12, 0, 12, 7, 0 }) } }));

    const char* texturas = "Texturas y ambientes";
    add (texturas, "Nube de reverb", fx ({ { ReverbSend, R4, { 0.2f, 0.5f, 0.8f, 0.5f, 0.3f, 0.7f, 0.9f, 0.4f }, 1.0f },
                                           { LowPass, R1, cuts ({ 3000, 8000 }), 1.0f } }));
    add (texturas, "Ecos dispersos", fx ({ { DelaySend, R16, gate ("x......-...o....x.....-.......o.") } }));
    add (texturas, "Catedral a tiempo", fx ({ { ReverbSend, R4, gate (".-.x") }, { LowPass, R4, cuts ({ 18000, 6000, 18000, 4000 }), 0.5f } }));
    add (texturas, "Marea", fx ({ { LowPass, R1, cuts ({ 900, 6000, 2000, 12000 }), 1.0f }, { Volume, R1, { 0.7f, 1.0f, 0.8f, 1.0f }, 1.0f },
                                  { Pan, R1, pans ({ -0.3f, 0.3f, 0.0f }), 1.0f } }));
    add (texturas, "Destellos", fx ({ { Pitch, R4, semis ({ 0, 12, 7, 12 }), 0.0f }, { ReverbSend, R4, { 0.6f } } }));

    const char* sutiles = "Sutiles";
    add (sutiles, "Movimiento sutil", fx ({ { LowPass, R2, cuts ({ 5000, 9000, 14000, 9000, 6000, 12000, 16000, 8000 }), 1.0f } }));
    add (sutiles, "Vaivén suave", fx ({ { Volume, R8, { 1.0f, 0.82f, 0.92f, 0.82f }, 0.7f } }));
    add (sutiles, "Aire en los tiempos", fx ({ { HighPass, R4, cuts ({ 20, 120, 20, 160 }), 0.6f }, { ReverbSend, R8, gate ("...o...o") } }));
    add (sutiles, "Eco discreto", fx ({ { DelaySend, R4, gate (".......o") } }));
    add (sutiles, "Respiro estéreo", fx ({ { Pan, R1, pans ({ -0.25f, 0.25f }), 1.0f } }));

    const char* extremos = "Intensos y experimentales";
    add (extremos, "Destrucción rítmica", fx ({ { Drive, R16, gate ("x..-x..-x.x.x--x") }, { Volume, R16, gate ("xx.xx.xxxx.xx.x.") },
                                                { LowPass, R8, cuts ({ 18000, 3000, 9000, 1200 }) } }));
    add (extremos, "Caos controlado", fx ({ { Pitch, R16, semis ({ 0, 7, -5, 12, 0 }) }, { Pan, R16, pans ({ -0.9f, 0.4f, 0.9f, -0.3f, 0.0f, 0.7f, -0.6f }) },
                                            { LowPass, R16, cuts ({ 400, 9000, 1500, 18000, 700, 3000, 12000, 900, 5000, 2000, 15000 }) } }));
    add (extremos, "Máquina rota", fx ({ { Volume, R32, gate ("xx.x.xxx.x..x") }, { Pitch, R16, semis ({ 0, -12, 0, 12, -7, 0, 5 }) },
                                         { Drive, R8, gate ("o.x.o..x") } }));
    add (extremos, "Agujero negro", fx ({ { ReverbSend, R2, { 0.5f, 1.0f } }, { LowPass, R1, cuts ({ 12000, 3000, 900, 300 }), 1.0f },
                                          { Pitch, R1, semis ({ 0, 0, -12, -12 }) } }));
    return list;
}

//==============================================================================
// ARP · SEQ: each lane is as long as its values (16 at most); lanes not given stay at their default.
struct ArpBuilder
{
    ArpPreset p;

    ArpBuilder (const char* category, const char* name)
    {
        p.name = juce::String::fromUTF8 (name);
        p.category = juce::String::fromUTF8 (category);
    }
    ArpBuilder& lane (int l, const std::vector<float>& v)
    {
        const int n = juce::jlimit (1, StepSeq::maxSteps, (int) v.size());
        const auto r = StepSeq::laneRange (l);
        p.pattern.length[(size_t) l] = n;
        for (int k = 0; k < StepSeq::maxSteps; ++k)
            p.pattern.value[(size_t) l][(size_t) k] = juce::jlimit (r.lo, r.hi, v[(size_t) (k % n)]);
        return *this;
    }
    // x: a step that plays, .: a rest
    ArpBuilder& on (const char* s)
    {
        std::vector<float> v;
        for (; *s != 0; ++s)
            if (*s != ' ')
                v.push_back (*s == 'x' ? 1.0f : 0.0f);
        return lane (StepSeq::On, v);
    }
    static std::vector<float> f (std::initializer_list<int> x) { std::vector<float> v; for (const int i : x) v.push_back ((float) i); return v; }
    ArpBuilder& notes (std::initializer_list<int> x)   { return lane (StepSeq::Note, f (x)); }
    ArpBuilder& oct (std::initializer_list<int> x)     { return lane (StepSeq::Octave, f (x)); }
    ArpBuilder& vel (std::initializer_list<int> x)     { return lane (StepSeq::Velocity, f (x)); }
    ArpBuilder& rat (std::initializer_list<int> x)     { return lane (StepSeq::Ratchet, f (x)); }
    ArpBuilder& gates (std::vector<float> x)           { return lane (StepSeq::Gate, x); }
    ArpBuilder& chance (std::vector<float> x)          { return lane (StepSeq::Chance, x); }
    // Arp with its Estilo, Ritmo and Octavas; Seq with its Dirección and Ritmo
    ArpBuilder& arp (int style, int rate, int octaves) { p.mode = 0; p.style = style; p.rate = rate; p.octaves = octaves; return *this; }
    ArpBuilder& seq (int direction, int rate)          { p.mode = 1; p.direction = direction; p.rate = rate; return *this; }
    ArpBuilder& swing (float s)                        { p.swing = s; return *this; }
    ArpBuilder& gate (float g)                         { p.gate = g; return *this; }
};

// Estilo, Dirección and Ritmo in the order of their parameters' choices
enum { Up, Down, UpDown, DownUp, AsPlayed, RandomOrder, Chord };
enum { Forward, Backward, Pendulum, RandomDir };
enum { A1, A2, A4d, A4, A4T, A8d, A8, A8T, A16d, A16, A16T, A32 };

std::vector<ArpPreset> makeArp()
{
    std::vector<ArpPreset> list;
    const auto add = [&list] (ArpBuilder& b) { list.push_back (b.p); };

    const char* arps = "Arpegios";
    { ArpBuilder b (arps, "Subida clásica");       b.arp (Up, A16, 2); add (b); }
    { ArpBuilder b (arps, "Bajada clásica");       b.arp (Down, A16, 2); add (b); }
    { ArpBuilder b (arps, "Sube y baja");          b.arp (UpDown, A16, 2).vel ({ 115, 85, 95, 85 }); add (b); }
    { ArpBuilder b (arps, "Cascada lenta");        b.arp (Down, A8, 3).gate (150).vel ({ 120, 110, 100, 90, 80, 70 }); add (b); }
    { ArpBuilder b (arps, "Ola en tresillos");     b.arp (DownUp, A8T, 2); add (b); }
    { ArpBuilder b (arps, "Subida con quinta");    b.arp (Up, A16, 2).notes ({ 0, 0, 0, 4 }); add (b); }
    { ArpBuilder b (arps, "Arpegio de acordes");   b.arp (Chord, A4, 1).gates ({ 0.9f }).vel ({ 110, 80 }); add (b); }

    const char* ritmicos = "Patrones rítmicos";
    { ArpBuilder b (ritmicos, "Síncopa");          b.arp (Up, A16, 2).on ("x..x..x...x..x.."); add (b); }
    { ArpBuilder b (ritmicos, "Tresillo 3-3-2");   b.arp (UpDown, A16, 1).on ("x..x..x.").vel ({ 120, 0, 0, 100, 0, 0, 110, 0 }); add (b); }
    { ArpBuilder b (ritmicos, "Galope");           b.arp (Up, A16, 2).on ("x.xxx.xxx.xxx.xx").vel ({ 120, 0, 80, 90 }); add (b); }
    { ArpBuilder b (ritmicos, "Funk");             b.arp (AsPlayed, A16, 1).on ("x.xxx.x..xx.x.xx").gates ({ 0.3f }).swing (20).vel ({ 120, 70, 90, 70 }); add (b); }
    { ArpBuilder b (ritmicos, "Contratiempo house"); b.arp (Up, A8, 1).on (".x").gates ({ 0.4f }); add (b); }
    { ArpBuilder b (ritmicos, "Dembow");           b.arp (Down, A16, 1).on ("x..x..x.x..x..x.").gates ({ 0.35f }); add (b); }
    { ArpBuilder b (ritmicos, "Shuffle");          b.arp (Up, A8, 2).swing (60).gates ({ 0.5f }); add (b); }
    { ArpBuilder b (ritmicos, "Clave 2-3");        b.arp (UpDown, A16, 2).on ("..x.x...x..x..x."); add (b); }

    const char* melodias = "Secuencias melódicas";
    { ArpBuilder b (melodias, "Melodía en la escala"); b.seq (Forward, A16).notes ({ 0, 2, 4, 7, 4, 2, 0, -3 }); add (b); }
    { ArpBuilder b (melodias, "Bajo caminante");   b.seq (Forward, A4).notes ({ 0, 2, 4, 5, 7, 5, 4, 2 }).gates ({ 0.9f }).oct ({ -1 }); add (b); }
    { ArpBuilder b (melodias, "Pregunta y respuesta"); b.seq (Forward, A8).on ("xxx.xx..xxx.x...").notes ({ 0, 2, 4, 0, 4, 2, 0, 0, 4, 5, 7, 0, 2, 0, 0, 0 }); add (b); }
    { ArpBuilder b (melodias, "Motivo barroco");   b.seq (Forward, A16).notes ({ 0, 2, 4, 2, 0, 4, 7, 4, 5, 4, 2, 4, 0, -1, 0, 2 }); add (b); }
    { ArpBuilder b (melodias, "Ostinato oscuro");  b.seq (Forward, A8).notes ({ 0, 0, 2, 0, 3, 0, 2, -1 }).oct ({ -1 }).gates ({ 0.6f }); add (b); }
    { ArpBuilder b (melodias, "Línea ácida");      b.seq (Forward, A16).notes ({ 0, 0, 7, 0, 2, 0, 9, 4 }).oct ({ -1, 0, -1, -1, 0, -1, -1, 0 })
                                                    .gates ({ 0.4f, 1.6f, 0.4f, 0.4f, 1.6f, 0.4f, 0.4f, 1.6f }).vel ({ 127, 80, 110, 80, 127, 80, 110, 90 }); add (b); }
    { ArpBuilder b (melodias, "Campanas");         b.seq (Backward, A8).notes ({ 0, 4, 7, 9, 7, 4 }).oct ({ 1 }).gates ({ 2.0f }).vel ({ 110, 80, 95, 75, 90, 70 }); add (b); }
    { ArpBuilder b (melodias, "Bajo sincopado");   b.seq (Forward, A16).on ("x..x..x...x.x...").notes ({ 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 3, 0, 2, 0, 0, 0 }).oct ({ -1 }).gates ({ 0.7f }); add (b); }

    const char* repetidas = "Notas repetidas";
    { ArpBuilder b (repetidas, "Repetición en semicorcheas"); b.seq (Forward, A16).vel ({ 127, 70, 90, 70 }).gates ({ 0.4f }); add (b); }
    { ArpBuilder b (repetidas, "Doble golpe");     b.arp (Up, A8, 2).rat ({ 2 }); add (b); }
    { ArpBuilder b (repetidas, "Trémolo");         b.seq (Forward, A32).vel ({ 110, 60 }).gates ({ 0.5f }); add (b); }
    { ArpBuilder b (repetidas, "Repeticiones crecientes"); b.arp (Up, A4, 2).rat ({ 1, 2, 3, 4 }).gates ({ 0.8f }); add (b); }
    { ArpBuilder b (repetidas, "Martillo de octavas"); b.seq (Forward, A16).oct ({ 0, 1 }).vel ({ 120, 90 }).gates ({ 0.35f }); add (b); }

    const char* dinamica = "Velocidad y duración";
    { ArpBuilder b (dinamica, "Acentos");          b.arp (Up, A16, 2).vel ({ 127, 55, 80, 55, 100, 55, 80, 55 }); add (b); }
    { ArpBuilder b (dinamica, "Crescendo");        b.arp (UpDown, A16, 2).vel ({ 30, 36, 42, 49, 56, 63, 70, 77, 84, 91, 98, 105, 112, 118, 123, 127 }); add (b); }
    { ArpBuilder b (dinamica, "Staccato");         b.arp (UpDown, A16, 2).gates ({ 0.15f }); add (b); }
    { ArpBuilder b (dinamica, "Legato largo");     b.arp (Up, A8, 1).gates ({ 1.8f }).gate (150); add (b); }
    { ArpBuilder b (dinamica, "Corto y largo");    b.arp (Down, A8, 2).gates ({ 0.2f, 1.0f }).vel ({ 90, 120 }); add (b); }

    const char* movimiento = "Movimiento y variación";
    { ArpBuilder b (movimiento, "Probabilidad");   b.arp (RandomOrder, A16, 2).chance ({ 1.0f, 0.6f, 0.8f, 0.5f }); add (b); }
    { ArpBuilder b (movimiento, "Péndulo");        b.seq (Pendulum, A16).notes ({ 0, 1, 2, 3, 4, 5, 6, 7 }); add (b); }
    { ArpBuilder b (movimiento, "Paseo al azar");  b.seq (RandomDir, A16T).notes ({ 0, 2, 4, 7, 9, 11 }).gates ({ 0.6f }); add (b); }
    { ArpBuilder b (movimiento, "Deriva polirrítmica"); b.arp (Up, A16, 2).on ("xx.xx.x").notes ({ 0, 2, 0, 4, -1 }).vel ({ 120, 80, 95 }); add (b); }
    { ArpBuilder b (movimiento, "Octavas que saltan"); b.arp (Up, A16, 1).oct ({ 0, 1, 0, -1, 2 }); add (b); }
    { ArpBuilder b (movimiento, "Respuesta en eco"); b.seq (Forward, A16d).notes ({ 0, 0, 0, 4, 4, 4, 2, 2 }).vel ({ 120, 75, 45, 120, 75, 45, 110, 60 }); add (b); }

    const char* minimal = "Minimalistas";
    { ArpBuilder b (minimal, "Pulso de negras");   b.seq (Forward, A4).gates ({ 0.5f }); add (b); }
    { ArpBuilder b (minimal, "Dos notas");         b.seq (Forward, A2).notes ({ 0, 4 }).gates ({ 0.9f }); add (b); }
    { ArpBuilder b (minimal, "Fase");              b.seq (Forward, A16).on ("xxxxx.xxxxx").notes ({ 0, 2, 4, 0, 2, 4, 5, 2, 4, 0, 2, 4 }); add (b); }

    const char* complejos = "Complejos";
    { ArpBuilder b (complejos, "Cinco contra cuatro"); b.arp (Up, A16, 2).on ("xx.x.").notes ({ 0, 2, 0, 4 }).oct ({ 0, 0, 1 }); add (b); }
    { ArpBuilder b (complejos, "Arpegio con giros"); b.arp (AsPlayed, A16, 2).notes ({ 0, 2, -1, 4, 0, 1 }).rat ({ 1, 1, 1, 2, 1, 1, 3, 1 }); add (b); }
    { ArpBuilder b (complejos, "Frase larga");     b.seq (Forward, A16).on ("xxx.xx.xxx.x.xx.")
                                                    .notes ({ 0, 2, 4, 4, 5, 4, 2, 7, 6, 4, 4, 2, 0, -1, 0, 0 }).oct ({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 })
                                                    .vel ({ 120, 80, 100, 0, 110, 75, 0, 120, 90, 100, 0, 85, 0, 70, 115, 0 }).gates ({ 0.5f, 0.3f, 0.8f, 0.5f, 1.2f, 0.3f, 0.5f, 0.9f }); add (b); }

    const char* resoluciones = "Resoluciones";
    { ArpBuilder b (resoluciones, "Redondas");     b.arp (Up, A1, 1).gates ({ 1.0f }); add (b); }
    { ArpBuilder b (resoluciones, "Negras con puntillo"); b.arp (Up, A4d, 2); add (b); }
    { ArpBuilder b (resoluciones, "Tresillos de negra"); b.arp (UpDown, A4T, 2); add (b); }
    { ArpBuilder b (resoluciones, "Corcheas con puntillo"); b.arp (Down, A8d, 2); add (b); }
    { ArpBuilder b (resoluciones, "Fusas");        b.arp (UpDown, A32, 3).gates ({ 0.6f }); add (b); }
    return list;
}
}

const std::vector<FxPreset>& stepFx()
{
    static const auto list = makeStepFx();
    return list;
}

const std::vector<ArpPreset>& arp()
{
    static const auto list = makeArp();
    return list;
}
}
