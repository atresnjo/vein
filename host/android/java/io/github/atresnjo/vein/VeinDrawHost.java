package io.github.atresnjo.vein;

import android.view.View;
import java.nio.charset.StandardCharsets;

/** What host/android/draw/draw.blood calls: kinds, components, facets and services of part A3, by their numbers and names. */
final class VeinDrawHost {
    private VeinDrawHost() {}

    private static final int K_ICON = 7;

    static View kind(int slot, int kind) { return kind == K_ICON ? VeinImageSymbol.make(slot) : VeinDraw.make(slot); }
    /** OP_TEXT: a canvas has its operations in it, a symbol its name. */
    static void text(View v, byte[] b, float size, int weight, int light, int dark) {
        if (v instanceof VeinImageSymbol) VeinImageSymbol.set(v, new String(b, StandardCharsets.UTF_8), size, weight, light, dark); else VeinDraw.ops(v, b);
    }

    static View made(int slot, String name) {
        switch (name) {
            case "image": return VeinImage.make(slot);
            case "plot": return VeinDrawPlot.make(slot);
            case "effect": return VeinDrawEffect.make(slot);
            default: return VeinDraw.shade(slot);
        }
    }
    static void set(View v, byte[] args) {
        if (v instanceof VeinImage) VeinImage.set(v, args);
        else if (v instanceof VeinDrawPlot) VeinDrawPlot.set(v, args);
        else if (v instanceof VeinDrawEffect) VeinDrawEffect.set(v, args);
        else VeinDraw.shadeSet(v, args);
    }
    static void gone(View v) { VeinImage.gone(v); VeinDrawEffect.gone(v); }

    /** Empty bytes when the node lost it. True when the node was decorated for the first time: its paint goes to that now. */
    static boolean facet(View v, int id, byte[] b) {
        if (id != 601 && v instanceof Vein.Holder) v = ((Vein.Holder) v).inside();
        if (v == null) return false;
        boolean was = VeinDrawDecor.of(v) != null;
        switch (id) {
            case 190: VeinImageSymbol.style(v, b); break;
            case 203: VeinDrawEffect.filter(v, b); break;
            case 207: VeinDrawEffect.shade(v, b); break;
            case 208: VeinDraw.morph(v, b.length == 0 ? -1 : VeinDraw.f(VeinDraw.wrap(b))); break;
            case 601: VeinDrawEffect.through(v, b); break;
            case 603: VeinDrawEffect.drive(v, b); break;
            default: VeinDrawDecor.facet(v, id, b);
        }
        return !was && VeinDrawDecor.of(v) != null;
    }

    static void call(String name, int request, byte[] args) { if (name.startsWith("image.")) VeinImage.call(name, request, args); else VeinImagePicture.call(name, request, args); }
}
