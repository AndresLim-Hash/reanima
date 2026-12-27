    // 27-12-2026: what each correction changes, to be heard: the same notes and settings in the published version and in the new one
    // (this file is compiled with both). REANIMA_ESCUCHA: the folder they go to; REANIMA_VERSION: "A" or "B".
    { "ESCUCHA", []
      {
          const juce::File to (juce::SystemStats::getEnvironmentVariable ("REANIMA_ESCUCHA", folder.getChildFile ("escucha").getFullPathName()));
          const auto version = juce::SystemStats::getEnvironmentVariable ("REANIMA_VERSION", "B"), only = juce::SystemStats::getEnvironmentVariable ("REANIMA_SOLO", {});
          to.createDirectory();
          const auto here = juce::File::getCurrentWorkingDirectory();
          const auto all = here.getChildFile ("samples_prueba/all samples"), iowa = here.getChildFile ("samples_referencia/iowa");
          const auto drums = all.getChildFile ("GIO_OP_89_drum_loop_groove.wav"), drums2 = all.getChildFile ("OSS_TL_82_drum_loop_full_pusherman.wav"),
                     ambient = all.getChildFile ("007_Ambient_Loops_Dm_110BPM.wav"), piano = all.getChildFile ("RKU_CTM_Piano_One_Shot_Drama_C.wav"),
                     cello = iowa.getChildFile ("Cello.arco.ff.sulA.C4.stereo.aif");
          for (const auto& f : { drums, drums2, ambient, piano, cello }) if (! f.existsAsFile()) { check (false, "ESCUCHA: falta un sample", f.getFullPathName()); return; }
          juce::String text; int made = 0;

          // The host plays while the notes come (its place moves on), with the settings moved by `turn` once a block
          const auto play = [] (Rig& r, double seconds, const std::vector<Event>& events, double bpm = 0.0, const std::function<void (double)>& turn = {})
          {
              const int total = (int) (seconds * r.rate); Audio out (2, total), buf (std::max (4, r.proc.getTotalNumInputChannels()), r.block); out.clear();
              if (bpm > 0.0) { r.proc.setPlayHead (&r.tempo); r.tempo.bpm = bpm; r.tempo.playing = true; }
              for (int now = 0, k = 0; now < total; now += r.block, ++k)
              {
                  const int n = std::min (r.block, total - now); r.tempo.ppq = now / r.rate * r.tempo.bpm / 60.0;
                  if (turn) turn (now / r.rate);
                  juce::MidiBuffer m; for (const auto& e : events) if (const auto at = (juce::int64) std::llround (e.at * r.rate); at >= now && at < now + n) m.addEvent (e.m, (int) (at - now));
                  Audio view (buf.getArrayOfWritePointers(), std::max (2, r.proc.getTotalNumInputChannels()), n); view.clear(); r.proc.processBlock (view, m);
                  for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, now, view, ch, 0, n);
                  if (k % 16 == 0) r.proc.serviceMessageThread();
              }
              r.proc.setPlayHead (nullptr); return out;
          };
          const auto notes = [] (double at, double length, std::vector<int> keys, int v = 100) { std::vector<Event> e; for (const int k : keys) { e.push_back ({ at, on (1, k, v) }); e.push_back ({ at + length, off (1, k) }); } return e; };
          const auto join = [] (std::vector<std::vector<Event>> parts) { std::vector<Event> e; for (auto& p : parts) e.insert (e.end(), p.begin(), p.end()); return e; };
          const auto ready = [] (Rig& r, const juce::File& f) { r.proc.engine.keySeeds.store (true); r.proc.loadSampleNow (f); r.wait(); };
          const auto settle = [] (Rig& r) { for (int i = 0; i < 30; ++i) { juce::Thread::sleep (10); r.proc.serviceMessageThread(); } r.wait(); r.run (0.3, {}); };
          const auto loop = [] (Rig& r, int algo) { r.set (P::PlayMode, (float) P::PlayLoop); r.set (P::LoopKind, 0.0f); r.set (P::LoopWarp, 1.0f); r.set (P::LoopSync, 1.0f); r.set (P::LoopAlgo, (float) algo); r.proc.serviceMessageThread(); r.wait(); };
          const auto save = [&] (const juce::String& name, const Audio& a, double rate)
          {
              juce::WavAudioFormat wav; if (auto w = writerFor (wav, to.getChildFile (name + " - " + version + ".wav"), rate, 2, 24)) { w->writeFromAudioSampleBuffer (a, 0, a.getNumSamples()); ++made; }
              text << name << ": " << juce::String (db (a, 0.0, a.getNumSamples() / rate, rate), 1) << " dB, pico " << juce::String (juce::Decibels::gainToDecibels (a.getMagnitude (0, a.getNumSamples())), 1) << "; "; std::printf ("  %s\n", name.toRawUTF8()); std::fflush (stdout);
          };
          const auto want = [&] (const char* id) { return only.isEmpty() || juce::StringArray::fromTokens (only, " ", "").contains (id); };
          const auto chords = join ({ notes (0.05, 1.8, { 60, 64, 67 }), notes (2.05, 1.8, { 57, 60, 64 }), notes (4.05, 1.8, { 53, 57, 60 }), notes (6.05, 1.8, { 55, 59, 62 }) });

          // 01 to 05: engines and LOOP
          if (want ("01")) for (const int e : { (int) P::EngineResynth, (int) P::EngineDrone })
          { const auto own = std::make_unique<Rig> (96000.0, 256); Rig& r = *own; ready (r, drums); r.sustained(); r.set (P::Engine, (float) e); r.set (P::AmpR, 600.0f); settle (r); save (juce::String ("01 Agudos a 96 kHz, motor ") + (e == P::EngineResynth ? "C" : "F"), play (r, 6.0, join ({ notes (0.05, 2.4, { 60 }), notes (3.05, 2.4, { 60, 67 }) })), 96000.0); }
          if (want ("02")) { const auto own = std::make_unique<Rig> (48000.0, 512); Rig& r = *own; ready (r, ambient); loop (r, P::LoopComplex); settle (r); save ("02 LOOP Complex, una nota detras de otra", play (r, 9.0, join ({ notes (0.05, 1.7, { 60 }), notes (2.05, 1.7, { 62 }), notes (4.05, 0.7, { 60 }), notes (5.05, 0.7, { 65 }), notes (6.05, 1.7, { 60 }) }), 120.0), 48000.0); }
          if (want ("03")) { const auto own = std::make_unique<Rig> (48000.0, 2048); Rig& r = *own; ready (r, piano); loop (r, P::LoopComplex); r.set (P::LoopWarp, 1.0f); settle (r); save ("03 LOOP Complex, acordes con buffer de 2048", play (r, 8.5, chords, 120.0), 48000.0); }
          if (want ("04")) { const auto own = std::make_unique<Rig> (48000.0, 128); Rig& r = *own; ready (r, drums); loop (r, P::LoopBeatsAlgo); settle (r); save ("04 LOOP Beats a otro tempo (89 a 100)", play (r, 9.6, notes (0.0, 9.5, { 60 }), 100.0), 48000.0); }
          if (want ("05")) for (int k = 0; k < 4; ++k)      // the file as it is (no envelope of ours: with one, the bed is heard and not the file)
          { const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, k == 0 || k == 3 ? ambient : k == 1 ? drums2 : cello); if (k == 3) { r.sustained(); r.set (P::Engine, (float) P::EngineReenvelope); }
            const float from = r.get (P::StartPos); r.set (P::LoopOn, 1.0f); r.set (P::LoopStart, from); r.set (P::LoopEnd, from + 0.2f); r.set (P::FadeIn, 800.0f); settle (r); save ("05 Fundido de entrada con Bucle " + juce::String (k + 1), play (r, 8.0, notes (0.05, 7.5, { 60 })), 48000.0); }
          if (want ("06")) for (const int e : { (int) P::EngineReenvelope, (int) P::EngineHybrid })
          { const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, cello); r.set (P::Engine, (float) e); r.set (P::Stretch, 1.0f); r.set (P::VelAttack, 1.0f); r.set (P::AmpA, 60.0f); settle (r); save (juce::String ("06 Vel a Ataque, de fuerte a flojo, motor ") + (e == P::EngineReenvelope ? "B" : "D"), play (r, 8.5, join ({ notes (0.05, 1.8, { 60 }, 120), notes (2.05, 1.8, { 60 }, 80), notes (4.05, 1.8, { 60 }, 45), notes (6.05, 1.8, { 60 }, 20) })), 48000.0); }
          if (want ("07")) { const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, cello); r.sustained(); r.set (P::Engine, (float) P::EngineGranular); settle (r); const auto size = [&r] (int id, float v) { r.proc.apvts.getParameter (P::defs()[(size_t) id].id)->setValueNotifyingHost (v); };
                             save ("07 Motor E, mover Tamano y Densidad", play (r, 9.0, notes (0.05, 8.7, { 60, 67 }), 0.0, [&] (double t) { size (t < 4.5 ? P::GrainMs : P::GrainDensity, 0.5f + 0.4f * (float) std::sin (t * 3.0)); }), 48000.0); }
          if (want ("08")) { const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, cello); r.sustained(); r.set (P::Engine, (float) P::EngineResynth); r.set (P::EnvMode, (float) P::EnvSynth); r.set (P::AmpA, 4000.0f); r.set (P::AmpCurve, 5.0f); r.set (P::AmpR, 300.0f); r.set (P::MechType, 2.0f); r.set (P::MechOn, 1.0f); r.set (P::RelNoise, 1.0f); r.set (P::MechDown, 6.0f); settle (r);
                             save ("08 Arco con un ataque muy lento", play (r, 8.0, notes (0.05, 7.0, { 60 })), 48000.0); }
          if (want ("09")) { const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, cello); r.sustained(); r.set (P::FltOn, 1.0f); r.set (P::FltFreq, 1500.0f); settle (r); save ("09 Cambiar el tipo de FILTER con la nota sonando", play (r, 8.0, notes (0.05, 7.6, { 48, 60 }), 0.0, [&] (double t) { r.set (P::FltType, (float) ((int) t % 4)); }), 48000.0); }

          // 10 to 13: presets, ARP and CHD
          if (want ("10")) { const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, piano); r.proc.applyFactoryPreset (preset ("Al revés")); settle (r); save (u8 ("10 Preset Al revés"), play (r, 8.5, chords), 48000.0); }
          if (want ("11")) for (const char* name : { "Barrido de textura", "Nube coherente", "Cristales en suspensión" })     // (the two on the tempo do not use Densidad)
          { const int which = preset (name); if (which < 0) { text << "NO ESTA " << name << "; "; continue; } const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, cello); r.proc.applyFactoryPreset (which); settle (r); save ("11 Preset " + u8 (name), play (r, 8.5, chords, 120.0), 48000.0); }
          if (want ("12")) for (const char* name : { "Reese que habla", "Neuro con flanger" })
          { const int which = preset (name); if (which < 0) { text << "NO ESTA " << name << "; "; continue; } const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, piano); r.proc.applyFactoryPreset (which); settle (r); save ("12 Preset " + u8 (name), play (r, 8.5, join ({ notes (0.05, 1.8, { 36 }), notes (2.05, 1.8, { 39 }), notes (4.05, 1.8, { 34 }), notes (6.05, 1.8, { 36 }) }), 140.0), 48000.0); }
          if (want ("13")) for (const char* name : { "Breakbeat", "Amen", "Anillo industrial" })
          { const int which = PatternPresets::findStepFx (u8 (name)); if (which < 0) { text << "NO ESTA " << name << "; "; continue; } const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, drums2); loop (r, P::LoopAuto); r.proc.setStepFxPattern (PatternPresets::stepFx()[(size_t) which].pattern); r.set (P::StepFxOn, 1.0f); settle (r); save ("13 STEP FX " + u8 (name), play (r, 8.0, notes (0.0, 7.9, { 60 }), 120.0), 48000.0); }
          if (want ("14"))
          {
              const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, piano); r.sustained(); r.set (P::ArpOn, 1.0f); r.set (P::ArpMode, 1.0f); r.set (P::ArpSync, 1.0f); auto pat = r.proc.seqPattern(); pat.length.fill (8);
              static const float gate[8] { 2.0f, 0.25f, 0.25f, 0.9f, 2.0f, 0.25f, 0.25f, 0.9f };
              for (int s = 0; s < 8; ++s) { pat.value[StepSeq::On][(size_t) s] = 1.0f; pat.value[StepSeq::Note][(size_t) s] = 0.0f; pat.value[StepSeq::Octave][(size_t) s] = 0.0f; pat.value[StepSeq::Gate][(size_t) s] = gate[s]; }
              r.proc.setSeqPattern (pat); settle (r); save ("14 SEQ, notas cortas despues de una ligada", play (r, 8.0, notes (0.0, 7.9, { 60 }), 100.0), 48000.0);
          }
          if (want ("15"))
          { const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, piano); r.sustained(); r.set (P::KeySource, 0.0f); r.set (P::KeyRoot, 0.0f); r.set (P::KeyScale, 0.0f); r.set (P::ChdOn, 1.0f); r.set (P::ChdType, 2.0f); r.set (P::ArpOn, 1.0f); r.set (P::ArpSync, 1.0f); settle (r); save ("15 Acorde de CHD fuera de la escala, con ARP", play (r, 8.0, join ({ notes (0.05, 3.8, { 60 }), notes (4.05, 3.8, { 65 }) }), 110.0), 48000.0); }

          // 20 to 30: effects
          const auto drumsWith = [&] (const juce::String& name, const std::function<void (Rig&)>& set, double rate = 48000.0, int block = 128) { const auto own = std::make_unique<Rig> (rate, block); Rig& r = *own; ready (r, drums); loop (r, P::LoopAuto); set (r); settle (r); save (name, play (r, 6.0, notes (0.0, 5.9, { 60 }), 89.0), rate); };
          if (want ("20")) drumsWith ("20 Compresor multibanda con Mix al 50", [] (Rig& r) { fx (r, 0, Fx::Compressor, { { 0, -30.0f }, { 5, 1.0f }, { 6, 0.3f } }, 0.5f); });
          if (want ("21")) drumsWith ("21 Distorsion suave en BUS 1", [] (Rig& r) { fx (r, P::fxMainSlots, Fx::Distortion, { { 0, 1.0f }, { 1, 0.05f } }, 1.0f); r.set (P::FxBus1Send, 1.0f); r.set (P::FxBus1Level, 1.0f); });
          if (want ("22")) drumsWith ("22 Splitter en BUS 1", [] (Rig& r) { fx (r, P::fxMainSlots, Fx::SplitLH, {}, 1.0f); r.set (P::FxBus1Send, 1.0f); r.set (P::FxBus1Level, 1.0f); });
          if (want ("23")) drumsWith ("23 Filtro OSR con Mix al 50", [] (Rig& r) { fx (r, 0, Fx::Filter, { { 0, 1.0f }, { 1, 0.0f }, { 2, 1.0f }, { 3, 20.0f }, { 4, 0.0f } }, 0.5f); });
          if (want ("24")) { const auto own = std::make_unique<Rig> (48000.0, 1024); Rig& r = *own; ready (r, cello); r.sustained(); const auto& spec = Fx::spec (Fx::Utility).params[0]; fx (r, 0, Fx::Utility, { { 0, -20.0f } }, 1.0f); settle (r);
                             save ("24 Automatizar la Ganancia con buffer de 1024", play (r, 8.0, notes (0.05, 7.6, { 48, 55 }), 0.0, [&] (double t) { r.set (P::fxParam (0, 0), Fx::toNorm (spec, -10.0f - 10.0f * (float) std::cos (t * 6.0))); }), 48000.0); }
          if (want ("25")) { const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, piano); const auto& spec = Fx::spec (Fx::Reverb).params[1]; fx (r, 0, Fx::Reverb, { { 2, 4.0f } }, 0.6f); settle (r);
                             save (u8 ("25 Mover el Tamaño de la Reverb"), play (r, 9.0, chords, 0.0, [&] (double t) { r.set (P::fxParam (0, 1), Fx::toNorm (spec, 0.5f - 0.4f * (float) std::cos (t * 2.0))); }), 48000.0); }
          if (want ("26")) { const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, piano); fx (r, 0, Fx::Delay, { { 6, 0.6f }, { 8, 400.0f }, { 9, 1.0f } }, 0.6f); settle (r); const auto& spec = Fx::spec (Fx::Delay).params[8];
                             save ("26 Saltos del filtro del Delay", play (r, 8.5, chords, 120.0, [&] (double t) { r.set (P::fxParam (0, 8), Fx::toNorm (spec, (int) (t * 2.0) % 2 == 0 ? 400.0f : 8000.0f)); }), 48000.0); }
          if (want ("27")) { const int four = Fx::choicesOf (Fx::spec (Fx::Delay).params[3]).indexOf (u8 ("4 comp")); const auto own = std::make_unique<Rig>(); Rig& r = *own; ready (r, piano); fx (r, 0, Fx::Delay, { { 0, 1.0f }, { 3, (float) four }, { 4, (float) four }, { 6, 0.5f }, { 7, 0.0f } }, 0.5f); settle (r);
                             save (u8 ("27 Delay de 4 compases a 120"), play (r, 18.0, notes (0.0, 0.4, { 60, 64, 67 }), 120.0), 48000.0); }
          if (want ("28")) drumsWith ("28 Reverb a 96 kHz", [] (Rig& r) { fx (r, 0, Fx::Reverb, { { 0, 1.0f }, { 2, 3.0f }, { 6, 20000.0f } }, 0.5f); }, 96000.0, 256);
          if (want ("29")) { const auto own = std::make_unique<Rig> (44100.0, 128); Rig& r = *own; ready (r, piano); auto pat = r.proc.stepFxPattern(); pat.lane[0].target = StepFx::Drive; pat.lane[0].value.fill (1.0f); r.proc.setStepFxPattern (pat); r.set (P::StepFxOn, 1.0f); r.set (P::Transpose, 24.0f); settle (r);
                             save (u8 ("29 STEP FX Distorsión en notas agudas"), play (r, 8.0, join ({ notes (0.05, 0.9, { 72 }), notes (1.05, 0.9, { 76 }), notes (2.05, 0.9, { 79 }), notes (3.05, 0.9, { 84 }), notes (4.05, 0.9, { 83 }), notes (5.05, 0.9, { 79 }), notes (6.05, 1.4, { 86 }) }), 120.0), 44100.0); }
          if (want ("30")) drumsWith ("30 STEP FX Downsampler a 96 kHz", [] (Rig& r) { auto pat = r.proc.stepFxPattern(); pat.lane[0].target = StepFx::Downsample; pat.lane[0].length = 1; pat.lane[0].value.fill (0.8f); r.proc.setStepFxPattern (pat); r.set (P::StepFxOn, 1.0f); }, 96000.0, 256);
          if (want ("31")) drumsWith ("31 DIRECT muy fuerte", [] (Rig& r) { r.set (P::MstLimiter, 2.0f); r.set (P::Volume, 12.0f); });
          check (made > 0, "ESCUCHA: grabado", juce::String (made) + " archivos; " + text);
      } },
