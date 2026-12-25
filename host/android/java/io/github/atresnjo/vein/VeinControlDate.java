package io.github.atresnjo.vein;

import android.app.DatePickerDialog;
import android.app.TimePickerDialog;
import android.content.Context;
import android.content.res.ColorStateList;
import android.text.format.DateFormat;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.DatePicker;
import android.widget.LinearLayout;
import android.widget.NumberPicker;
import android.widget.TimePicker;
import java.text.DateFormatSymbols;
import java.util.Calendar;
import java.util.Locale;

/**
 * The system's pickers of dates and times. Compact, a button shows the date and one the time, and each opens the
 * system's dialog; graphical, its calendar and its clock stand in the page; on wheels, its older picker of dates does.
 * Times on wheels, months and durations are wheels put together here: Android has no picker for the last two, and its
 * wheels of a time know no step of minutes.
 */
public final class VeinControlDate extends VeinControl {
    static final int COMPACT = 0, FIELD = 1, GRAPHICAL = 2, WHEELS = 3;
    static final int DATE = 0, TIME = 1, DATE_TIME = 2, MONTH_YEAR = 3, TIMER = 4;

    private long value, min, max;
    private int look, parts, minutes = 1;
    private boolean seconds, off;
    private Button dateButton, timeButton;
    private DatePicker date;
    private TimePicker time;
    /** Month and year; or hours, minutes and seconds. */
    private NumberPicker one, two, three;
    private int firstYear;
    /** The wheels of a time: the hour, the minute by its step, and the half of the day where the clock has twelve hours. */
    private NumberPicker hour, minute, half;

    private VeinControlDate(Context c, int slot) { super(c, slot); }
    public static View make(int mode, int slot) {
        VeinControlDate v = new VeinControlDate(Vein.context, slot);
        v.ready();
        return v;
    }
    /** date_args. */
    public void set(long value, int look, int parts, long min, long max, int minutes, boolean seconds, boolean off, int tintLight, int tintDark) {
        boolean other = look != this.look || parts != this.parts || min != this.min || max != this.max || minutes != this.minutes || seconds != this.seconds;
        this.value = value; this.look = look; this.parts = parts; this.min = min; this.max = max;
        this.minutes = Math.max(1, Math.min(30, minutes)); this.seconds = seconds; this.off = off;
        tint(tintLight, tintDark);
        if (other) ready();
        again();
    }

    private boolean bounded() { return (min != 0 || max != 0) && max >= min; }
    private Calendar calendar() { Calendar c = Calendar.getInstance(); c.setTimeInMillis(value); return c; }

    /** Tells the app; what is outside its limits becomes the nearest limit. */
    private void picked(long ms) {
        if (quiet || off) return;
        if (bounded() && parts != TIMER) ms = Math.max(min, Math.min(max, ms));
        emit(ON_VALUE, 0, words((int) ms, (int) (ms >>> 32)));
        hush(this::show);
    }
    private void pickedDate(int y, int m, int d) { Calendar c = calendar(); c.set(y, m, d); picked(c.getTimeInMillis()); }
    private void pickedTime(int h, int m) {
        Calendar c = calendar();
        int step = Math.round(m / (float) minutes) * minutes;
        c.set(Calendar.HOUR_OF_DAY, h);
        c.set(Calendar.MINUTE, step < 60 ? step : 60 - minutes);
        c.set(Calendar.SECOND, 0);
        c.set(Calendar.MILLISECOND, 0);
        picked(c.getTimeInMillis());
    }

    /** Wheels turn up and down, the calendar goes sideways, and the hand of the clock goes round. */
    @Override int drags(float x, float y) {
        if (off || dateButton != null || timeButton != null) return 0;
        if (time != null && y >= time.getTop()) return 3;
        return date != null && look != WHEELS ? 1 : 2;
    }

    // ---- The widgets

    @Override View build(Context c) {
        dateButton = timeButton = null; date = null; time = null; one = two = three = hour = minute = half = null;
        LinearLayout all = new LinearLayout(c);
        boolean days = parts == DATE || parts == DATE_TIME, hours = parts == TIME || parts == DATE_TIME;
        if (parts == MONTH_YEAR) { months(c, all); return all; }
        if (parts == TIMER) { timer(c, all); return all; }
        if (look == COMPACT || look == FIELD) {
            all.setGravity(Gravity.CENTER_VERTICAL);
            if (days) all.addView(dateButton = button(c, v -> openDate()), new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.MATCH_PARENT));
            if (hours) all.addView(timeButton = button(c, v -> openTime()), new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.MATCH_PARENT));
            return all;
        }
        all.setOrientation(LinearLayout.VERTICAL);
        all.setGravity(Gravity.CENTER_HORIZONTAL);
        LinearLayout.LayoutParams wrap = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        if (days) {
            // The styles before Material's name no mode, which means wheels; their numbers take the theme of now.
            date = look == WHEELS ? new DatePicker(c, null, 0, android.R.style.Widget_Holo_DatePicker) : new DatePicker(c);
            if (look == WHEELS) wheelsOnly(date);
            Calendar at = calendar();
            date.init(at.get(Calendar.YEAR), at.get(Calendar.MONTH), at.get(Calendar.DAY_OF_MONTH), (v, y, m, d) -> pickedDate(y, m, d));
            limit(date);
            all.addView(date, wrap);
        }
        if (hours && look == WHEELS) {
            LinearLayout clock = new LinearLayout(c);
            clock(c, clock);
            all.addView(clock, wrap);
        } else if (hours) {
            time = new TimePicker(c);
            time.setIs24HourView(DateFormat.is24HourFormat(c));
            time.setOnTimeChangedListener((v, h, m) -> pickedTime(h, m));
            all.addView(time, new LinearLayout.LayoutParams(wrap));
        }
        return all;
    }
    @SuppressWarnings("deprecation")
    private static void wheelsOnly(DatePicker d) { d.setCalendarViewShown(false); d.setSpinnersShown(true); }
    private void limit(DatePicker d) { if (bounded()) { d.setMinDate(min); d.setMaxDate(max); } }

    private Button button(Context c, OnClickListener then) {
        Button b = new Button(c);
        b.setAllCaps(false);
        b.setSingleLine(true);
        b.setStateListAnimator(null);
        b.setElevation(0);
        b.setOnClickListener(then);
        return b;
    }
    private void openDate() {
        if (off) return;
        Calendar at = calendar();
        DatePickerDialog d = new DatePickerDialog(themed(), (v, y, m, day) -> pickedDate(y, m, day), at.get(Calendar.YEAR), at.get(Calendar.MONTH), at.get(Calendar.DAY_OF_MONTH));
        limit(d.getDatePicker());
        d.show();
    }
    private void openTime() {
        if (off) return;
        Calendar at = calendar();
        Context c = themed();
        new TimePickerDialog(c, (v, h, m) -> pickedTime(h, m), at.get(Calendar.HOUR_OF_DAY), at.get(Calendar.MINUTE), DateFormat.is24HourFormat(c)).show();
    }

    private static NumberPicker into(LinearLayout all, NumberPicker p, int width) { all.addView(p, new LinearLayout.LayoutParams(px(width), px(180), 1)); return p; }
    private void months(Context c, LinearLayout all) {
        Locale l = c.getResources().getConfiguration().getLocales().get(0);
        String[] names = DateFormatSymbols.getInstance(l).getMonths(), twelve = new String[12];
        System.arraycopy(names, 0, twelve, 0, 12);
        Calendar at = calendar(), lo = calendar(), hi = calendar();
        if (bounded()) { lo.setTimeInMillis(min); hi.setTimeInMillis(max); } else { lo.set(Calendar.YEAR, 1900); hi.set(Calendar.YEAR, 2100); }
        firstYear = Math.min(lo.get(Calendar.YEAR), at.get(Calendar.YEAR));
        String[] years = new String[Math.max(hi.get(Calendar.YEAR), at.get(Calendar.YEAR)) - firstYear + 1];
        for (int i = 0; i < years.length; i++) years[i] = String.format(l, "%d", firstYear + i);
        // In the order the language writes them in.
        String order = new String(DateFormat.getDateFormatOrder(c));
        boolean yearFirst = order.indexOf('y') >= 0 && order.indexOf('y') < order.indexOf('M');
        one = VeinControlWheel.wheel(c, i -> pickedMonth());
        two = VeinControlWheel.wheel(c, i -> pickedMonth());
        VeinControlWheel.fill(one, twelve, at.get(Calendar.MONTH));
        VeinControlWheel.fill(two, years, at.get(Calendar.YEAR) - firstYear);
        into(all, yearFirst ? two : one, 120);
        into(all, yearFirst ? one : two, 120);
    }
    private void pickedMonth() {
        Calendar c = calendar();
        int day = c.get(Calendar.DAY_OF_MONTH);
        c.set(Calendar.DAY_OF_MONTH, 1);
        c.set(Calendar.YEAR, firstYear + two.getValue());
        c.set(Calendar.MONTH, one.getValue());
        c.set(Calendar.DAY_OF_MONTH, Math.min(day, c.getActualMaximum(Calendar.DAY_OF_MONTH)));
        picked(c.getTimeInMillis());
    }
    private void timer(Context c, LinearLayout all) {
        Locale l = c.getResources().getConfiguration().getLocales().get(0);
        one = into(all, VeinControlWheel.wheel(c, i -> pickedTimer()), 80);
        two = into(all, VeinControlWheel.wheel(c, i -> pickedTimer()), 80);
        VeinControlWheel.fill(one, numbers(l, 24, 1), 0);
        VeinControlWheel.fill(two, numbers(l, 60, minutes), 0);
        if (seconds) { three = into(all, VeinControlWheel.wheel(c, i -> pickedTimer()), 80); VeinControlWheel.fill(three, numbers(l, 60, 1), 0); }
    }
    private void clock(Context c, LinearLayout all) {
        Locale l = c.getResources().getConfiguration().getLocales().get(0);
        boolean whole = DateFormat.is24HourFormat(c);
        hour = into(all, VeinControlWheel.wheel(c, i -> pickedClock()), 80);
        minute = into(all, VeinControlWheel.wheel(c, i -> pickedClock()), 80);
        String[] hours = numbers(l, whole ? 24 : 12, 1);
        if (!whole) hours[0] = String.format(l, "%d", 12);
        VeinControlWheel.fill(hour, hours, 0);
        VeinControlWheel.fill(minute, numbers(l, 60, minutes), 0);
        if (!whole) { half = into(all, VeinControlWheel.wheel(c, i -> pickedClock()), 80); VeinControlWheel.fill(half, DateFormatSymbols.getInstance(l).getAmPmStrings(), 0); }
    }
    private void pickedClock() { pickedTime(hour.getValue() + (half != null ? half.getValue() * 12 : 0), minute.getValue() * minutes); }
    private static String[] numbers(Locale l, int end, int step) {
        String[] all = new String[(end + step - 1) / step];
        for (int i = 0; i < all.length; i++) all[i] = String.format(l, end <= 24 ? "%d" : "%02d", i * step);
        return all;
    }
    private void pickedTimer() {
        long s = one.getValue() * 3600L + two.getValue() * (long) minutes * 60 + (three != null ? three.getValue() : 0);
        picked(s * 1000);
    }

    // ---- What the app said

    @Override void show() {
        Context c = inner.getContext();
        Calendar at = calendar();
        int tint = tint();
        for (Button b : new Button[] { dateButton, timeButton }) {
            if (b == null) continue;
            b.setText(b == dateButton ? DateFormat.getMediumDateFormat(c).format(at.getTime()) : DateFormat.getTimeFormat(c).format(at.getTime()));
            b.setEnabled(!off);
            if (tint != 0) b.setTextColor(ColorStateList.valueOf(off ? alpha(tint, 0.38f) : tint));
        }
        if (date != null) {
            int y = at.get(Calendar.YEAR), m = at.get(Calendar.MONTH), d = at.get(Calendar.DAY_OF_MONTH);
            if (date.getYear() != y || date.getMonth() != m || date.getDayOfMonth() != d) date.updateDate(y, m, d);
            date.setEnabled(!off);
        }
        if (time != null) {
            int h = at.get(Calendar.HOUR_OF_DAY), m = at.get(Calendar.MINUTE);
            if (time.getHour() != h) time.setHour(h);
            if (time.getMinute() != m) time.setMinute(m);
            time.setEnabled(!off);
        }
        if (hour != null) {
            int h = at.get(Calendar.HOUR_OF_DAY);
            stand(hour, half != null ? h % 12 : h);
            stand(minute, at.get(Calendar.MINUTE) / minutes);
            if (half != null) stand(half, h / 12);
        }
        if (parts == MONTH_YEAR) { stand(one, at.get(Calendar.MONTH)); stand(two, at.get(Calendar.YEAR) - firstYear); }
        if (parts == TIMER) {
            long s = Math.max(0, Math.min(86399, value / 1000));
            stand(one, (int) (s / 3600));
            stand(two, Math.min(two.getMaxValue(), Math.round(s % 3600 / 60 / (float) minutes)));
            if (three != null) stand(three, (int) (s % 60));
        }
        for (NumberPicker p : new NumberPicker[] { one, two, three, hour, minute, half }) if (p != null) { p.setEnabled(!off); p.setAlpha(off ? 0.38f : 1); }
    }
    private static void stand(NumberPicker p, int at) { if (at >= p.getMinValue() && at <= p.getMaxValue() && p.getValue() != at) p.setValue(at); }
}
