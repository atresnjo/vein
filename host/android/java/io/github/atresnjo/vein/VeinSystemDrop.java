package io.github.atresnjo.vein;

import android.app.Activity;
import android.content.ClipData;
import android.content.ClipDescription;
import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import android.view.DragAndDropPermissions;
import android.view.DragEvent;
import android.view.GestureDetector;
import android.view.MotionEvent;
import android.view.View;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.UUID;

/**
 * Files dragged into the app and out of it (vein/drop.blood), between apps side by side: facet 13 takes them, facet 230
 * lets them be dragged out after a long press. Dropped files are copies in the cache, as on iOS. Facet 220, the anchor
 * of a share sheet, means nothing on a phone, whose sheet comes up from the bottom.
 */
final class VeinSystemDrop {
    private VeinSystemDrop() {}

    private static final int ON_DROP = 10, ON_DRAGGED = 3300;
    private static final int ENTER = 0, MOVE = 1, LEAVE = 2, DROP = 3;

    /** What a node's view does with drags: what it takes, and what it gives. */
    private static final class Target implements View.OnDragListener, View.OnTouchListener {
        boolean takes, moves;
        String[] kinds = new String[0];
        String[] paths = new String[0];
        float x, y;
        boolean dragging;
        GestureDetector detector;

        @Override public boolean onDrag(View v, DragEvent e) {
            switch (e.getAction()) {
                case DragEvent.ACTION_DRAG_STARTED: return dragging || (takes && wanted(e.getClipDescription()));
                case DragEvent.ACTION_DRAG_ENTERED: if (takes) { at(v, e); tell(v, ENTER, null); } return true;
                case DragEvent.ACTION_DRAG_LOCATION: if (takes) { at(v, e); if (moves) tell(v, MOVE, null); } return true;
                case DragEvent.ACTION_DRAG_EXITED: if (takes) tell(v, LEAVE, null); return true;
                case DragEvent.ACTION_DROP: if (!takes) return false; at(v, e); dropped(v, e); return true;
                case DragEvent.ACTION_DRAG_ENDED:
                    if (dragging) { dragging = false; VeinSystem.say(v, ON_DRAGGED, e.getResult() ? 1 : 0, null); }
                    return true;
                default: return false;
            }
        }
        private void at(View v, DragEvent e) { float d = Vein.density; x = e.getX() / d; y = e.getY() / d; }
        private boolean wanted(ClipDescription d) {
            if (d == null) return false;
            if (kinds.length == 0) return true;
            for (String k : kinds) {
                String m = k.equals("image") ? "image/*" : k.equals("movie") ? "video/*" : k.equals("audio") ? "audio/*" : k.equals("text") ? "text/*" : VeinSystemShare.mime(k);
                if (m != null && d.hasMimeType(m)) return true;
            }
            return false;
        }
        private void tell(View v, int phase, String[] files) {
            VeinSystem.Out o = new VeinSystem.Out().u32(phase).f32(x).f32(y).list(files == null ? new String[0] : files).f32(v.getWidth() / Vein.density);
            VeinSystem.say(v, ON_DROP, 0, o.bytes());
        }
        /** Copies what was dropped into a folder of the cache, each in a folder of its own so that names stay. */
        private void dropped(View v, DragEvent e) {
            Activity a = Vein.activity;
            DragAndDropPermissions allowed = a == null ? null : a.requestDragAndDropPermissions(e);
            ClipData clip = e.getClipData();
            Context c = VeinSystem.app();
            if (clip == null || c == null) { tell(v, LEAVE, null); return; }
            File dir = new File(c.getCacheDir(), "vein-drop/" + UUID.randomUUID());
            ContentResolver r = c.getContentResolver();
            VeinSystem.disk.execute(() -> {
                ArrayList<String> files = new ArrayList<>();
                for (int i = 0; i < clip.getItemCount(); i++) {
                    ClipData.Item it = clip.getItemAt(i);
                    File own = new File(dir, Integer.toString(i));
                    try {
                        if (!own.mkdirs()) continue;
                        Uri u = it.getUri();
                        if (u != null) {
                            File to = new File(own, name(r, u));
                            try (InputStream in = r.openInputStream(u)) { if (in == null) continue; VeinSystemDisk.copy(in, new FileOutputStream(to)); }
                            files.add(to.getPath());
                        } else if (it.getText() != null) {
                            File to = new File(own, "text.txt");
                            try (FileOutputStream o = new FileOutputStream(to)) { o.write(VeinSystem.utf8(it.getText().toString())); }
                            files.add(to.getPath());
                        }
                    } catch (Exception x) {
                        android.util.Log.w(VeinSystem.TAG, "a dropped file", x);
                    }
                }
                VeinSystem.post(() -> {
                    if (allowed != null) allowed.release();
                    tell(v, files.isEmpty() ? LEAVE : DROP, files.toArray(new String[0]));
                });
            });
        }
        private static String name(ContentResolver r, Uri u) {
            try (Cursor c = r.query(u, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
                if (c != null && c.moveToFirst() && c.getString(0) != null) return c.getString(0).replace('/', '_');
            } catch (RuntimeException e) { /* none */ }
            String last = u.getLastPathSegment();
            return last == null ? "file" : last.substring(last.lastIndexOf('/') + 1);
        }

        // ---- Dragging out, after a long press

        @Override public boolean onTouch(View v, MotionEvent e) {
            if (detector != null) detector.onTouchEvent(e);
            v.onTouchEvent(e);
            return true;
        }
        void lift(View v) {
            if (paths.length == 0) return;
            ClipData clip = null;
            ContentResolver r = v.getContext().getContentResolver();
            for (String p : paths) {
                try {
                    Uri u = VeinSystemShare.address(p);
                    String t = r.getType(u);
                    ClipData.Item it = new ClipData.Item(u);
                    if (clip == null) clip = new ClipData(new ClipDescription("", new String[] { t == null ? "application/octet-stream" : t }), it);
                    else clip.addItem(it);
                } catch (Exception e) {
                    android.util.Log.w(VeinSystem.TAG, "cannot drag " + p, e);
                }
            }
            if (clip == null) return;
            // Android tells the start while it starts: the view wants to hear the end of its own drag.
            dragging = true;
            if (!v.startDragAndDrop(clip, new View.DragShadowBuilder(v), null, View.DRAG_FLAG_GLOBAL | View.DRAG_FLAG_GLOBAL_URI_READ)) dragging = false;
        }
    }

    /** A tag of the view, not a weak map: the target's drag detector holds the view, which would keep it for good. */
    private static final int R_TARGET = 0x56450603;
    private static Target targetOf(View v) { Object o = v.getTag(R_TARGET); return o instanceof Target ? (Target) o : null; }

    private static Target target(View v) {
        Target t = targetOf(v);
        if (t == null) { t = new Target(); v.setTag(R_TARGET, t); v.setOnDragListener(t); }
        return t;
    }
    private static void forget(View v, Target t) {
        if (t.takes || t.paths.length > 0) return;
        v.setOnDragListener(null);
        v.setTag(R_TARGET, null);
    }

    /** Facet 13: whether every step is told, and the kinds it takes ("" all). */
    static void dropping(int slot, View v, byte[] bytes) {
        if (v == null) return;
        if (bytes.length == 0) { Target t = targetOf(v); if (t != null) { t.takes = false; forget(v, t); } return; }
        VeinSystem.In a = new VeinSystem.In(bytes);
        Target t = target(v);
        t.takes = true;
        t.moves = a.bool();
        String kinds = a.str().trim();
        t.kinds = kinds.isEmpty() ? new String[0] : kinds.split("\\s*,\\s*");
    }

    /** Facet 230: the paths that can be dragged out. */
    static void dragging(int slot, View v, byte[] bytes) {
        if (v == null) return;
        Target t = target(v);
        t.paths = bytes.length == 0 ? new String[0] : new VeinSystem.In(bytes).list();
        if (t.paths.length == 0) {
            if (t.detector != null) { VeinGesture.beside(v, null); t.detector = null; }
            forget(v, t);
            return;
        }
        if (t.detector == null) {
            Target held = t;
            t.detector = new GestureDetector(v.getContext(), new GestureDetector.SimpleOnGestureListener() {
                @Override public boolean onDown(MotionEvent e) { return true; }
                @Override public void onLongPress(MotionEvent e) { held.lift(v); }
            });
            // The view's touch listener is VeinGesture's, which hands every touch on to this as well.
            VeinGesture.beside(v, held.detector::onTouchEvent);
        }
    }
}
