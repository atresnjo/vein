package io.github.atresnjo.vein;

import android.app.Activity;
import android.app.KeyguardManager;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.hardware.biometrics.BiometricManager;
import android.hardware.biometrics.BiometricPrompt;
import android.os.Build;
import android.os.CancellationSignal;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyPermanentlyInvalidatedException;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.nio.ByteBuffer;
import java.security.KeyPairGenerator;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.PublicKey;
import java.security.SecureRandom;
import java.security.spec.MGF1ParameterSpec;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.OAEPParameterSpec;
import javax.crypto.spec.PSource;
import javax.crypto.spec.SecretKeySpec;

/**
 * Settings and secrets of system/settings.blood, and who holds the device. Settings are SharedPreferences. A secret is
 * kept encrypted beside them, by a key of the Android Keystore that never leaves it:
 *
 * - `Unlocked`: AES in the Keystore that works only while the device is unlocked;
 * - `Started`: AES in the Keystore, from the first unlock on;
 * - `Owner`: an RSA key whose private half works only after the user showed a finger, a face, or (from Android 11) the
 *   device's code, each time. A secret is encrypted with a new AES key of its own, which the public half wraps, so that
 *   keeping one asks nothing; reading it shows the system's prompt.
 */
final class VeinSystemSecret {
    private VeinSystemSecret() {}

    private static final String SETTINGS = "vein.settings", SECRETS = "vein.secrets";
    private static final String STORE = "AndroidKeyStore";
    private static final String[] ALIAS = { "vein.secret.unlocked", "vein.secret.started", "vein.secret.owner" };
    private static final ExecutorService keys = Executors.newSingleThreadExecutor(r -> { Thread t = new Thread(r, "vein.secrets"); t.setDaemon(true); return t; });

    static Context app() { return VeinSystem.app(); }

    // ---- Settings

    private static SharedPreferences settings() { return app().getSharedPreferences(SETTINGS, Context.MODE_PRIVATE); }
    static void set(String name, String value) { settings().edit().putString(name, value).apply(); }
    static void unset(String name) { settings().edit().remove(name).apply(); }
    static void clear() { settings().edit().clear().apply(); }
    static void all(int request) {
        VeinSystem.Out o = new VeinSystem.Out();
        for (java.util.Map.Entry<String, ?> e : settings().getAll().entrySet()) o.str(e.getKey()).str(String.valueOf(e.getValue()));
        VeinSystem.reply(request, VeinSystem.DONE, o.bytes());
    }

    // ---- Secrets

    private static SharedPreferences secrets() { return app().getSharedPreferences(SECRETS, Context.MODE_PRIVATE); }
    private static KeyStore store() throws Exception { KeyStore k = KeyStore.getInstance(STORE); k.load(null); return k; }

    private static SecretKey aes(int guard) throws Exception {
        KeyStore k = store();
        if (k.containsAlias(ALIAS[guard])) return (SecretKey) k.getKey(ALIAS[guard], null);
        KeyGenParameterSpec.Builder b = new KeyGenParameterSpec.Builder(ALIAS[guard], KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256);
        if (guard == 0) b.setUnlockedDeviceRequired(true);
        KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, STORE);
        g.init(b.build());
        return g.generateKey();
    }
    private static PublicKey owner() throws Exception {
        KeyStore k = store();
        if (!k.containsAlias(ALIAS[2])) {
            KeyGenParameterSpec.Builder b = new KeyGenParameterSpec.Builder(ALIAS[2], KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setKeySize(2048).setDigests(KeyProperties.DIGEST_SHA256, KeyProperties.DIGEST_SHA1)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_RSA_OAEP).setUserAuthenticationRequired(true);
            if (Build.VERSION.SDK_INT >= 30) b.setUserAuthenticationParameters(0, KeyProperties.AUTH_BIOMETRIC_STRONG | KeyProperties.AUTH_DEVICE_CREDENTIAL);
            KeyPairGenerator g = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_RSA, STORE);
            g.initialize(b.build());
            return g.generateKeyPair().getPublic();
        }
        return k.getCertificate(ALIAS[2]).getPublicKey();
    }
    private static final OAEPParameterSpec OAEP = new OAEPParameterSpec("SHA-256", "MGF1", MGF1ParameterSpec.SHA1, PSource.PSpecified.DEFAULT);
    private static Cipher rsa() throws Exception { return Cipher.getInstance("RSA/ECB/OAEPWithSHA-256AndMGF1Padding"); }

    /** `secret.keep`: a name, the guard and the bytes. What is kept: the guard, then the parts of each. */
    static void keep(int request, VeinSystem.In a) {
        String name = a.str();
        int guard = Math.max(0, Math.min(2, a.u32()));
        byte[] secret = a.blob();
        keys.execute(() -> {
            try {
                ByteBuffer out;
                if (guard < 2) {
                    Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
                    c.init(Cipher.ENCRYPT_MODE, aes(guard));
                    byte[] iv = c.getIV(), sealed = c.doFinal(secret);
                    out = ByteBuffer.allocate(2 + iv.length + sealed.length);
                    out.put((byte) guard).put((byte) iv.length).put(iv).put(sealed);
                } else {
                    if (!secure()) { VeinSystem.reply(request, VeinSystem.UNSUPPORTED, "the device has no lock"); return; }
                    byte[] raw = new byte[32];
                    new SecureRandom().nextBytes(raw);
                    Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
                    c.init(Cipher.ENCRYPT_MODE, new SecretKeySpec(raw, "AES"));
                    byte[] iv = c.getIV(), sealed = c.doFinal(secret);
                    Cipher w = rsa();
                    w.init(Cipher.ENCRYPT_MODE, owner(), OAEP);
                    byte[] wrapped = w.doFinal(raw);
                    out = ByteBuffer.allocate(4 + wrapped.length + iv.length + sealed.length);
                    out.put((byte) 2).put((byte) iv.length).putShort((short) wrapped.length).put(wrapped).put(iv).put(sealed);
                }
                secrets().edit().putString(name, Base64.encodeToString(out.array(), Base64.NO_WRAP)).commit();
                VeinSystem.done(request);
            } catch (Exception e) {
                VeinSystem.reply(request, VeinSystem.FAILED, VeinSystem.why(e));
            }
        });
    }

    /** `secret.get`: a name and the reason the prompt shows for one of the owner's. */
    static void get(int request, VeinSystem.In a) {
        String name = a.str(), reason = a.str();
        String kept = secrets().getString(name, null);
        if (kept == null) { VeinSystem.reply(request, VeinSystem.NOTHING, "no secret named " + name); return; }
        byte[] all = Base64.decode(kept, Base64.NO_WRAP);
        ByteBuffer b = ByteBuffer.wrap(all);
        int guard = b.get();
        if (guard < 2) {
            keys.execute(() -> {
                try {
                    int n = b.get();
                    byte[] iv = new byte[n];
                    b.get(iv);
                    byte[] sealed = new byte[b.remaining()];
                    b.get(sealed);
                    Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
                    c.init(Cipher.DECRYPT_MODE, aes(guard), new GCMParameterSpec(128, iv));
                    VeinSystem.reply(request, VeinSystem.DONE, c.doFinal(sealed));
                } catch (Exception e) {
                    VeinSystem.reply(request, VeinSystem.DENIED, VeinSystem.why(e));
                }
            });
            return;
        }
        int n = b.get();
        int w = b.getShort();
        byte[] wrapped = new byte[w], iv = new byte[n];
        b.get(wrapped);
        b.get(iv);
        byte[] sealed = new byte[b.remaining()];
        b.get(sealed);
        Cipher unwrap;
        try {
            unwrap = rsa();
            unwrap.init(Cipher.DECRYPT_MODE, (PrivateKey) store().getKey(ALIAS[2], null), OAEP);
        } catch (KeyPermanentlyInvalidatedException e) {
            VeinSystem.reply(request, VeinSystem.DENIED, "the device's lock changed since the secret was kept");
            return;
        } catch (Exception e) {
            VeinSystem.reply(request, VeinSystem.FAILED, VeinSystem.why(e));
            return;
        }
        ask(reason, true, new BiometricPrompt.CryptoObject(unwrap), request, result -> {
            try {
                Cipher u = result.getCryptoObject().getCipher();
                byte[] raw = u.doFinal(wrapped);
                Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
                c.init(Cipher.DECRYPT_MODE, new SecretKeySpec(raw, "AES"), new GCMParameterSpec(128, iv));
                VeinSystem.reply(request, VeinSystem.DONE, c.doFinal(sealed));
            } catch (Exception e) {
                VeinSystem.reply(request, VeinSystem.FAILED, VeinSystem.why(e));
            }
        });
    }

    static void forget(int request, String name) {
        boolean had = secrets().contains(name);
        secrets().edit().remove(name).apply();
        if (had) VeinSystem.done(request); else VeinSystem.reply(request, VeinSystem.NOTHING, "no secret named " + name);
    }

    // ---- Who holds the device

    static boolean secure() {
        KeyguardManager k = (KeyguardManager) app().getSystemService(Context.KEYGUARD_SERVICE);
        return k != null && k.isDeviceSecure();
    }
    @SuppressWarnings("deprecation")
    private static boolean biometrics() {
        Context c = app();
        if (Build.VERSION.SDK_INT >= 30) {
            BiometricManager m = c.getSystemService(BiometricManager.class);
            return m != null && m.canAuthenticate(BiometricManager.Authenticators.BIOMETRIC_WEAK) == BiometricManager.BIOMETRIC_SUCCESS;
        }
        if (Build.VERSION.SDK_INT >= 29) {
            BiometricManager m = c.getSystemService(BiometricManager.class);
            return m != null && m.canAuthenticate() == BiometricManager.BIOMETRIC_SUCCESS;
        }
        try {
            android.hardware.fingerprint.FingerprintManager f = c.getSystemService(android.hardware.fingerprint.FingerprintManager.class);
            return f != null && f.isHardwareDetected() && f.hasEnrolledFingerprints();
        } catch (SecurityException e) {
            return false;
        }
    }
    /** `biometry`: the sensor (1 finger, 2 face, 3 eye), whether it is ready, and whether the device has a code. */
    static void biometry(int request) {
        PackageManager pm = app().getPackageManager();
        int sensor = pm.hasSystemFeature(PackageManager.FEATURE_FINGERPRINT) ? 1
            : Build.VERSION.SDK_INT >= 29 && pm.hasSystemFeature(PackageManager.FEATURE_FACE) ? 2
            : Build.VERSION.SDK_INT >= 29 && pm.hasSystemFeature(PackageManager.FEATURE_IRIS) ? 3 : 0;
        VeinSystem.reply(request, VeinSystem.DONE, new VeinSystem.Out().u32(sensor).bool(biometrics()).bool(secure()).bytes());
    }

    interface Then { void then(BiometricPrompt.AuthenticationResult result); }

    /** The system's prompt; `then` hears a success, a failure answers the request. */
    @SuppressWarnings("deprecation")
    private static void ask(String reason, boolean passcode, BiometricPrompt.CryptoObject crypto, int request, Then then) {
        Activity a = Vein.activity;
        if (a == null) { VeinSystem.reply(request, VeinSystem.FAILED, "the app has no window"); return; }
        boolean code = passcode && Build.VERSION.SDK_INT >= (crypto != null ? 30 : 29);
        if (!biometrics() && !(code && secure())) {
            // Before Android 10 the device's code has a screen of its own.
            if (passcode && crypto == null && secure()) { confirmCode(a, reason, request); return; }
            VeinSystem.reply(request, VeinSystem.UNSUPPORTED, secure() ? "no finger or face is set up" : "the device has no lock");
            return;
        }
        CharSequence title = a.getApplicationInfo().loadLabel(a.getPackageManager());
        BiometricPrompt.Builder b = new BiometricPrompt.Builder(a).setTitle(title);
        if (!reason.isEmpty()) b.setSubtitle(reason);
        if (Build.VERSION.SDK_INT >= 30) {
            int how = crypto != null ? BiometricManager.Authenticators.BIOMETRIC_STRONG : BiometricManager.Authenticators.BIOMETRIC_WEAK;
            b.setAllowedAuthenticators(code ? how | BiometricManager.Authenticators.DEVICE_CREDENTIAL : how);
        } else if (Build.VERSION.SDK_INT >= 29 && code) {
            b.setDeviceCredentialAllowed(true);
        }
        if (!code) b.setNegativeButton(a.getString(android.R.string.cancel), a.getMainExecutor(), (d, w) -> VeinSystem.reply(request, VeinSystem.CANCELLED, (byte[]) null));
        BiometricPrompt.AuthenticationCallback heard = new BiometricPrompt.AuthenticationCallback() {
            @Override public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult r) { then.then(r); }
            @Override public void onAuthenticationError(int error, CharSequence words) { VeinSystem.reply(request, refused(error), String.valueOf(words)); }
        };
        try {
            BiometricPrompt p = b.build();
            if (crypto != null) p.authenticate(crypto, new CancellationSignal(), a.getMainExecutor(), heard);
            else p.authenticate(new CancellationSignal(), a.getMainExecutor(), heard);
        } catch (RuntimeException e) {
            VeinSystem.reply(request, VeinSystem.FAILED, VeinSystem.why(e));
        }
    }
    private static int refused(int error) {
        switch (error) {
            case BiometricPrompt.BIOMETRIC_ERROR_USER_CANCELED: case BiometricPrompt.BIOMETRIC_ERROR_CANCELED:
                return VeinSystem.CANCELLED;
            case BiometricPrompt.BIOMETRIC_ERROR_NO_BIOMETRICS: case BiometricPrompt.BIOMETRIC_ERROR_HW_NOT_PRESENT: case BiometricPrompt.BIOMETRIC_ERROR_HW_UNAVAILABLE:
            case BiometricPrompt.BIOMETRIC_ERROR_NO_DEVICE_CREDENTIAL:
                return VeinSystem.UNSUPPORTED;
            case BiometricPrompt.BIOMETRIC_ERROR_LOCKOUT: case BiometricPrompt.BIOMETRIC_ERROR_LOCKOUT_PERMANENT:
                return VeinSystem.DENIED;
            default:
                return VeinSystem.FAILED;
        }
    }
    @SuppressWarnings("deprecation")
    private static void confirmCode(Activity a, String reason, int request) {
        KeyguardManager k = (KeyguardManager) a.getSystemService(Context.KEYGUARD_SERVICE);
        Intent i = k == null ? null : k.createConfirmDeviceCredentialIntent(a.getApplicationInfo().loadLabel(a.getPackageManager()), reason);
        if (i == null) { VeinSystem.reply(request, VeinSystem.UNSUPPORTED, "the device has no lock"); return; }
        VeinSystemAsk.start(i, (code, data, failed) -> {
            if (code == Activity.RESULT_OK) VeinSystem.done(request);
            else VeinSystem.reply(request, failed ? VeinSystem.FAILED : VeinSystem.CANCELLED, (byte[]) null);
        });
    }

    /** `biometry.confirm`: the reason, and whether the device's code may stand in. */
    static void confirm(int request, VeinSystem.In a) {
        String reason = a.str();
        boolean passcode = a.bool();
        ask(reason, passcode, null, request, r -> VeinSystem.done(request));
    }
}
