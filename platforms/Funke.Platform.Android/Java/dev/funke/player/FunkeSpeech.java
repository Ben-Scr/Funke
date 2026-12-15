package dev.funke.player;

import android.content.Context;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.util.Log;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * C# TextToSpeech: the phone's speech engine. The engine starts on the first call; requests made before it is ready
 * wait for it. Every utterance answers {"status": "done" | "stopped" | "noLanguage" | "error"}.
 */
public final class FunkeSpeech {
    private static final String TAG = "Funke";
    private static final Object sLock = new Object();
    private static TextToSpeech sTts;
    private static boolean sReady;
    private static final List<FunkeRequests.Request> sWaiting = new ArrayList<>();

    private FunkeSpeech() {}

    /** "&lt;id&gt;\n{"text", "language", "rate", "pitch", "queue"}" -> "ok". */
    public static String speak(String argument) {
        FunkeRequests.Request request = FunkeRequests.parse(argument);
        if (request == null) return "error:arguments";
        Context context = FunkeBridge.getActivity();
        if (context == null) return "error:noActivity";
        synchronized (sLock) {
            if (sTts == null) start(context.getApplicationContext());
            if (!sReady) {
                sWaiting.add(request);
                return "ok";
            }
        }
        say(request);
        return "ok";
    }

    public static String stop(String unused) {
        synchronized (sLock) {
            for (FunkeRequests.Request waiting : sWaiting) FunkeRequests.finish(waiting.id, "stopped");
            sWaiting.clear();
            if (sTts != null && sReady) sTts.stop();
        }
        return "ok";
    }

    public static String isSpeaking(String unused) {
        synchronized (sLock) {
            return (sTts != null && sReady && sTts.isSpeaking()) || !sWaiting.isEmpty() ? "1" : "0";
        }
    }

    private static void start(Context context) {
        sTts = new TextToSpeech(context, new TextToSpeech.OnInitListener() {
            @Override public void onInit(int status) {
                List<FunkeRequests.Request> waiting;
                synchronized (sLock) {
                    waiting = new ArrayList<>(sWaiting);
                    sWaiting.clear();
                    if (status != TextToSpeech.SUCCESS) {
                        Log.w(TAG, "TextToSpeech: no speech engine (" + status + ")");
                        sTts = null; // the next call tries again
                    } else {
                        sReady = true;
                    }
                }
                for (FunkeRequests.Request request : waiting) {
                    if (status == TextToSpeech.SUCCESS) say(request);
                    else FunkeRequests.fail(request.id, "noEngine");
                }
            }
        });
        sTts.setOnUtteranceProgressListener(new UtteranceProgressListener() {
            @Override public void onStart(String utteranceId) {}
            @Override public void onDone(String utteranceId) { answer(utteranceId, "done"); }
            @Override public void onError(String utteranceId) { answer(utteranceId, "error"); }
            @Override public void onStop(String utteranceId, boolean interrupted) { answer(utteranceId, "stopped"); }
        });
    }

    private static void answer(String utteranceId, String status) {
        try {
            FunkeRequests.finish(Integer.parseInt(utteranceId), status);
        } catch (NumberFormatException ignored) {}
    }

    private static void say(FunkeRequests.Request request) {
        TextToSpeech tts;
        synchronized (sLock) { tts = sTts; }
        if (tts == null) {
            FunkeRequests.fail(request.id, "noEngine");
            return;
        }
        String language = request.args.optString("language");
        if (!language.isEmpty()) {
            int result = tts.setLanguage(Locale.forLanguageTag(language));
            if (result == TextToSpeech.LANG_MISSING_DATA || result == TextToSpeech.LANG_NOT_SUPPORTED) {
                FunkeRequests.finish(request.id, "noLanguage");
                return;
            }
        } else {
            tts.setLanguage(Locale.getDefault());
        }
        tts.setSpeechRate((float)request.args.optDouble("rate", 1.0));
        tts.setPitch((float)request.args.optDouble("pitch", 1.0));
        String text = request.args.optString("text");
        int max = TextToSpeech.getMaxSpeechInputLength();
        if (text.length() > max) text = text.substring(0, max);
        int mode = request.args.optBoolean("queue") ? TextToSpeech.QUEUE_ADD : TextToSpeech.QUEUE_FLUSH;
        if (tts.speak(text, mode, new Bundle(), Integer.toString(request.id)) != TextToSpeech.SUCCESS)
            FunkeRequests.fail(request.id, "speak");
    }
}
