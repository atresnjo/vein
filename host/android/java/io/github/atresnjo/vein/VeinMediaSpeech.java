package io.github.atresnjo.vein;

import android.content.Intent;
import android.os.Bundle;
import android.speech.RecognitionListener;
import android.speech.RecognizerIntent;
import android.speech.SpeechRecognizer;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.Locale;
import java.util.Set;

/** Words heard and words said: mobile/speech.blood with Android's SpeechRecognizer, system/feel.blood's voice with TextToSpeech. */
final class VeinMediaSpeech {
    private VeinMediaSpeech() {}

    // ---- Listening

    /** The microphone is one, so a new session ends the one before. */
    private static Hearing current;

    static VeinMedia.Stop listen(long ticket, VeinMedia.Args a) {
        String lang = a.str();
        boolean interim = a.bool();
        if (current != null) current.end("");
        Hearing h = new Hearing(ticket, lang, interim);
        current = h;
        // The source is there once this returns.
        Vein.main.post(() -> {
            if (h.over) return;
            VeinMedia.permit("speech", ok -> { if (h.over) return; if (ok) h.start(); else h.end("the microphone is not allowed"); });
        });
        return h;
    }
    /** `stop_speech`: what was heard is finished, then it ends. */
    static void stop() { if (current != null) current.finish(); }

    /**
     * One session. Android ends each time the user pauses; until the app stops it, it begins again and goes on from the
     * words it has, and it ends by itself once nobody says anything more.
     */
    private static final class Hearing implements VeinMedia.Stop, RecognitionListener {
        private final long ticket;
        private final String lang;
        private final boolean interim;
        private final VeinMedia.Alive alive;
        private SpeechRecognizer from;
        private String had = "";
        private boolean over, told, finishing;
        private int busy;

        Hearing(long ticket, String lang, boolean interim) {
            this.ticket = ticket; this.lang = lang; this.interim = interim;
            alive = VeinMedia.source(ticket, new VeinMedia.Stop[] { this });
        }
        private void emit(int code, byte[] body) { VeinMedia.emit(alive, ticket, code, 0, body); }

        void start() {
            if (!SpeechRecognizer.isRecognitionAvailable(Vein.context)) { end("this device recognizes no speech"); return; }
            if (from == null) {
                from = SpeechRecognizer.createSpeechRecognizer(Vein.context);
                from.setRecognitionListener(this);
            }
            Intent i = new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
                .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
                .putExtra(RecognizerIntent.EXTRA_PARTIAL_RESULTS, interim)
                .putExtra(RecognizerIntent.EXTRA_CALLING_PACKAGE, Vein.context.getPackageName());
            if (!lang.isEmpty()) i.putExtra(RecognizerIntent.EXTRA_LANGUAGE, lang.replace('_', '-'));
            from.startListening(i);
        }
        private void again(int ms) { Vein.main.postDelayed(() -> { if (over) return; if (finishing) done(); else start(); }, ms); }

        void finish() {
            if (over || finishing) return;
            finishing = true;
            if (from == null) { end(""); return; }
            from.stopListening();
            // It may have nothing more to say, and then says nothing at all.
            Vein.main.postDelayed(() -> { if (!over) done(); }, 4000);
        }
        private void done() { if (!had.isEmpty()) words(had, true); end(""); }
        void end(String wrong) {
            if (over) return;
            over = true;
            if (from != null) { from.cancel(); from.destroy(); from = null; }
            emit(VeinMedia.ON_HEARD_END, VeinMedia.utf8(wrong));
            if (current == this) current = null;
        }
        @Override public void stop() { end(""); }

        private void words(String all, boolean last) { emit(VeinMedia.ON_HEARD, new VeinMedia.Out().u32(last ? 1 : 0).str(all).done()); }
        private static String best(Bundle b) {
            ArrayList<String> all = b == null ? null : b.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION);
            return all == null || all.isEmpty() || all.get(0) == null ? "" : all.get(0).trim();
        }
        private String with(String more) { return had.isEmpty() ? more : more.isEmpty() ? had : had + " " + more; }

        @Override public void onReadyForSpeech(Bundle b) { busy = 0; if (!over && !told) { told = true; emit(VeinMedia.ON_HEARD_START, null); } }
        @Override public void onPartialResults(Bundle b) { String s = best(b); if (!over && interim && !s.isEmpty()) words(with(s), false); }
        @Override public void onResults(Bundle b) {
            if (over) return;
            String s = best(b);
            had = with(s);
            if (finishing || s.isEmpty()) { done(); return; }
            if (interim) words(had, false);
            again(50);
        }
        @Override public void onError(int code) {
            if (over) return;
            // Nothing was said: that is an end, not a mistake.
            if (finishing || code == SpeechRecognizer.ERROR_NO_MATCH || code == SpeechRecognizer.ERROR_SPEECH_TIMEOUT) { done(); return; }
            // The session before is still on its way out.
            if ((code == SpeechRecognizer.ERROR_RECOGNIZER_BUSY || code == SpeechRecognizer.ERROR_CLIENT) && busy++ < 3) { again(300); return; }
            if (!had.isEmpty()) words(had, true);
            end(wrong(code));
        }
        private static String wrong(int code) {
            switch (code) {
                case SpeechRecognizer.ERROR_NETWORK: case SpeechRecognizer.ERROR_NETWORK_TIMEOUT: return "speech recognition needs the network, which does not answer";
                case SpeechRecognizer.ERROR_AUDIO: return "the microphone cannot be read";
                case SpeechRecognizer.ERROR_INSUFFICIENT_PERMISSIONS: return "speech recognition is not allowed";
                case SpeechRecognizer.ERROR_LANGUAGE_NOT_SUPPORTED: case SpeechRecognizer.ERROR_LANGUAGE_UNAVAILABLE: return "speech recognition does not know this language";
                default: return "speech recognition failed (" + code + ")";
            }
        }
        @Override public void onBeginningOfSpeech() {}
        @Override public void onRmsChanged(float db) {}
        @Override public void onBufferReceived(byte[] b) {}
        @Override public void onEndOfSpeech() {}
        @Override public void onEvent(int kind, Bundle b) {}
    }

    // ---- The voice

    /**
     * It keeps its own queue and gives Android one piece at a time, so that it can be held: Android's voice can only
     * stop, so it stops and begins again with the word it was at.
     */
    static final class Voice {
        private Voice() {}

        private static final class Said {
            int request;
            String text, voice;
            float rate, pitch, volume;
            /** Where the piece being read begins and ends, and the word it is at. */
            int from, end, at;
        }
        private static final ArrayDeque<Said> queue = new ArrayDeque<>();
        private static Said now;
        private static TextToSpeech speaker;
        private static boolean ready, held;
        private static int serial;
        private static final ArrayList<android.speech.tts.Voice> voices = new ArrayList<>();
        /** What waits for the engine: true when there is one. */
        private static final ArrayList<VeinMedia.Then> waiting = new ArrayList<>();

        static void call(String name, int request, VeinMedia.Args a) {
            switch (name) {
                case "speech.say": {
                    Said s = new Said();
                    s.request = request;
                    s.text = a.str();
                    s.voice = a.str();
                    s.rate = between(a.f32());
                    s.pitch = between(a.f32());
                    s.volume = Math.max(0, Math.min(1, a.f32()));
                    queue.add(s);
                    engine(ok -> { if (ok) next(); else if (queue.remove(s)) VeinMedia.replyText(request, VeinMedia.UNSUPPORTED, "this device has no voice"); });
                    return;
                }
                case "speech.hush": hush(); break;
                case "speech.hold": hold(a.bool()); break;
                default:
                    engine(ok -> { if (ok) list(request); else VeinMedia.replyText(request, VeinMedia.UNSUPPORTED, "this device has no voice"); });
                    return;
            }
            VeinMedia.reply(request, VeinMedia.DONE, null);
        }
        private static float between(float x) { return !(x > 0.5f) ? 0.5f : Math.min(x, 2); }

        private static void engine(VeinMedia.Then then) {
            if (ready) { then.then(true); return; }
            waiting.add(then);
            if (speaker != null) return;
            speaker = new TextToSpeech(Vein.context.getApplicationContext(), status -> Vein.main.post(() -> {
                if (status != TextToSpeech.SUCCESS) { speaker.shutdown(); speaker = null; answer(false); return; }
                speaker.setOnUtteranceProgressListener(new Progress());
                TextToSpeech from = speaker;
                // The first list of the voices takes a moment.
                VeinMedia.work.execute(() -> {
                    ArrayList<android.speech.tts.Voice> all = new ArrayList<>();
                    try {
                        Set<android.speech.tts.Voice> got = from.getVoices();
                        if (got != null) for (android.speech.tts.Voice v : got) if (v.getFeatures() == null || !v.getFeatures().contains(TextToSpeech.Engine.KEY_FEATURE_NOT_INSTALLED)) all.add(v);
                    } catch (RuntimeException e) { VeinMedia.complain("voices", e); }
                    all.sort(Comparator.comparing((android.speech.tts.Voice v) -> v.getLocale().toLanguageTag()).thenComparing(android.speech.tts.Voice::getName));
                    Vein.main.post(() -> { voices.addAll(all); ready = true; answer(true); });
                });
            }));
        }
        private static void answer(boolean ok) {
            ArrayList<VeinMedia.Then> all = new ArrayList<>(waiting);
            waiting.clear();
            for (VeinMedia.Then t : all) t.then(ok);
        }

        private static void next() {
            if (!ready || held || now != null) return;
            now = queue.poll();
            if (now != null) speak();
        }
        /** Reads on from `at`: as much as Android takes in one go, up to a gap between words. */
        private static void speak() {
            Said s = now;
            while (s.at < s.text.length() && Character.isWhitespace(s.text.charAt(s.at))) s.at++;
            s.from = s.at;
            s.end = s.text.length();
            int most = Math.max(200, TextToSpeech.getMaxSpeechInputLength() - 1);
            if (s.end - s.from > most) {
                s.end = s.from + most;
                for (String gap : new String[] { "\n", ". ", " " }) {
                    int cut = s.text.lastIndexOf(gap, s.end - gap.length());
                    if (cut > s.from) { s.end = cut + gap.length(); break; }
                }
            }
            if (s.from >= s.end) { ended(VeinMedia.DONE, null); return; }
            pick(s.voice);
            speaker.setSpeechRate(s.rate);
            speaker.setPitch(s.pitch);
            Bundle how = new Bundle();
            how.putFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, s.volume);
            if (speaker.speak(s.text.substring(s.from, s.end), TextToSpeech.QUEUE_FLUSH, how, String.valueOf(++serial)) != TextToSpeech.SUCCESS) ended(VeinMedia.FAILED, "the voice did not begin");
        }
        /** A voice by its id, or the one of a language; else the user's. */
        private static void pick(String name) {
            android.speech.tts.Voice usual = null;
            try { usual = speaker.getDefaultVoice(); } catch (RuntimeException e) { VeinMedia.complain("voice", e); }
            if (!name.isEmpty()) {
                for (android.speech.tts.Voice v : voices) if (v.getName().equals(name)) { speaker.setVoice(v); return; }
                if (speaker.setLanguage(Locale.forLanguageTag(name.replace('_', '-'))) >= TextToSpeech.LANG_AVAILABLE) return;
            }
            if (usual != null) speaker.setVoice(usual); else speaker.setLanguage(Locale.getDefault());
        }
        private static void ended(int status, String words) {
            Said s = now;
            now = null;
            if (s != null) VeinMedia.reply(s.request, status, words == null ? null : VeinMedia.utf8(words));
            next();
        }

        private static void hush() {
            ArrayList<Said> all = new ArrayList<>(queue);
            if (now != null) all.add(0, now);
            queue.clear();
            now = null;
            held = false;
            serial++;
            if (speaker != null && ready) speaker.stop();
            for (Said s : all) VeinMedia.reply(s.request, VeinMedia.CANCELLED, null);
        }
        private static void hold(boolean on) {
            if (on == held || on && now == null && queue.isEmpty()) return;
            held = on;
            if (!on) { if (now != null) speak(); else next(); return; }
            serial++;
            if (speaker != null && ready) speaker.stop();
        }

        /** On a thread of the engine's; what is of a piece that was stopped does not count. */
        private static final class Progress extends UtteranceProgressListener {
            private static void on(String id, Runnable then) { Vein.main.post(() -> { if (now != null && !held && id.equals(String.valueOf(serial))) then.run(); }); }
            @Override public void onStart(String id) {}
            @Override public void onRangeStart(String id, int start, int end, int frame) { on(id, () -> now.at = Math.min(now.from + start, now.end)); }
            @Override public void onDone(String id) { on(id, () -> { now.at = now.end; speak(); }); }
            @SuppressWarnings("deprecation") @Override public void onError(String id) { onError(id, TextToSpeech.ERROR); }
            @Override public void onError(String id, int code) { on(id, () -> ended(VeinMedia.FAILED, "the voice failed (" + code + ")")); }
        }

        private static void list(int request) {
            VeinMedia.Out o = new VeinMedia.Out();
            for (android.speech.tts.Voice v : voices) {
                o.u32(v.getQuality() >= android.speech.tts.Voice.QUALITY_HIGH ? 1 : 0).str(v.getName());
                o.str(v.getLocale().getDisplayName() + " (" + v.getName() + ")").str(v.getLocale().toLanguageTag());
            }
            VeinMedia.reply(request, VeinMedia.DONE, o.done());
        }
    }
}
