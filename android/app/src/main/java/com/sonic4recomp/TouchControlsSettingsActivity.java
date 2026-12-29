package com.sonic4recomp;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.res.Configuration;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;

import java.util.Arrays;
import java.util.Locale;
import java.util.function.Consumer;
import java.util.function.IntConsumer;

/**
 * When the on-screen controls are shown, their layout, opacity, position and vibration. Opened over the game by the HUD
 * button, and from the launcher's audio and input page. Colours follow the launcher theme.
 */
public class TouchControlsSettingsActivity extends Activity {
    /** Language chosen in the launcher, which may differ from the system one. */
    static final String EXTRA_LANGUAGE = "language";

    private static final int[] CONTROL_IDS = {
            TouchControlsConfig.ID_DPAD,
            TouchControlsConfig.ID_ANALOG,
            TouchControlsConfig.ID_JUMP,
            TouchControlsConfig.ID_ACTION,
            TouchControlsConfig.ID_B,
            TouchControlsConfig.ID_PAUSE,
            TouchControlsConfig.ID_SUPER,
            TouchControlsConfig.ID_L1,
            TouchControlsConfig.ID_R1
    };

    private Context texts;
    private TouchControlsConfig config;
    /** The live controls when opened over the game, otherwise null. */
    private TouchControlsView live;
    private Button modeButton;
    /** Only shown while they mean something. */
    private LinearLayout autoOptions, reappearOptions, timeOptions, stickOptions, hapticOptions;
    private TextView offHint;
    private Switch oneShown;
    private boolean refreshing;
    private TextView opacityLabel;
    private SeekBar opacityBar;
    private TextView oneLabel;
    private SeekBar oneBar;
    private Spinner controls;
    private Switch edit;
    private ButtonLook look;
    private LinearLayout preview;

    static Context localized(Context context, Intent intent) {
        String language = intent == null ? null : intent.getStringExtra(EXTRA_LANGUAGE);
        if (language == null || language.isEmpty()) return context;
        Configuration configuration = new Configuration(context.getResources().getConfiguration());
        configuration.setLocale(Locale.forLanguageTag(language));
        return context.createConfigurationContext(configuration);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        texts = localized(this, getIntent());
        live = Sonic4Activity.getControlsView();
        config = live != null ? live.getConfig() : TouchControlsConfig.load(this);
        build();
    }

    private void build() {
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        int pad = dp(20);
        column.setPadding(pad, pad, pad, pad);

        TextView title = text(R.string.touch_title, 20, R.color.text_primary);
        title.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        add(column, title, 0);

        look = ButtonLook.load(this);
        add(column, text(R.string.glyphs_touch, 13, R.color.text_secondary), 16);
        add(column, spinner(new String[] {texts.getString(R.string.glyphs_classic), "Nintendo", "Xbox",
                "PlayStation", texts.getString(R.string.glyphs_generic_pad)}, look.touch, chosen -> {
            look.touch = chosen;
            if (live != null) live.setDesign(chosen);
            look.save(this);
            showPreview();
        }), 6);
        preview = new LinearLayout(this);
        add(column, preview, 6);
        add(column, text(R.string.glyphs_touch_hint, 12, R.color.text_secondary), 4);
        showPreview();

        String generic = " (" + texts.getString(R.string.glyphs_generic) + ")";
        add(column, text(R.string.glyphs_style, 13, R.color.text_secondary), 16);
        add(column, spinner(new String[] {texts.getString(R.string.glyphs_auto), "Nintendo Switch", "Xbox 360", "Xbox One",
                "Xbox Series X|S", "Xbox" + generic, "PlayStation 3", "PlayStation 4", "PlayStation 5",
                "PlayStation" + generic, texts.getString(R.string.glyphs_generic_pad),
                texts.getString(R.string.glyphs_letters)}, look.style, chosen -> {
            look.style = chosen;
            look.save(this);
        }), 6);
        add(column, text(R.string.glyphs_style_hint, 12, R.color.text_secondary), 4);

        addVisibility(column);

        add(column, text(R.string.touch_layout, 13, R.color.text_secondary), 16);
        modeButton = button(0, R.drawable.button_secondary);
        modeButton.setOnClickListener(v -> {
            config.layoutMode = isDpad()
                    ? TouchControlsConfig.MODE_ANALOG : TouchControlsConfig.MODE_DPAD;
            if (live != null) live.setLayoutMode(config.layoutMode);
            save();
            refresh();
        });
        add(column, modeButton, 6);
        stickOptions = group(column);
        add(stickOptions, text(R.string.touch_stick, 13, R.color.text_secondary), 12);
        add(stickOptions, spinner(new String[] {texts.getString(R.string.touch_fixed), texts.getString(R.string.touch_floating)},
                config.floating ? 1 : 0, chosen -> {
            config.floating = chosen == 1;
            save();
        }), 6);
        numberSlider(stickOptions, R.string.touch_dead_zone, "%", 0, TouchControlsConfig.MAX_DEAD_ZONE,
                config.deadZone, value -> config.deadZone = value);

        opacityLabel = text(0, 13, R.color.text_secondary);
        add(column, opacityLabel, 16);
        opacityBar = slider(255, value -> {
            config.globalOpacity = value;
            if (live != null) live.setGlobalOpacity(value);
            opacityLabel.setText(percent(R.string.touch_opacity, value));
        });
        add(column, opacityBar, 6);

        oneLabel = text(0, 13, R.color.text_secondary);
        add(column, oneLabel, 16);
        controls = new Spinner(this);
        controls.setAdapter(names(new String[] {
                        texts.getString(R.string.touch_dpad), texts.getString(R.string.touch_analog),
                        texts.getString(R.string.touch_jump), texts.getString(R.string.touch_time),
                        texts.getString(R.string.touch_back), texts.getString(R.string.touch_pause),
                        texts.getString(R.string.touch_super), "L1", "R1"}));
        controls.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> parent, View view, int position, long id) {
                refresh();
            }

            @Override
            public void onNothingSelected(AdapterView<?> parent) {}
        });
        add(column, controls, 6);
        oneShown = toggle(R.string.touch_show, true, checked -> {
            if (refreshing) return;
            TouchControlsConfig.ButtonConfig button = config.getButtonConfig(selectedControl());
            if (button != null) button.visible = checked;
            if (live != null) live.setElementVisible(selectedControl(), checked);
            save();
        });
        add(column, oneShown, 0);
        oneBar = slider(255, value -> {
            TouchControlsConfig.ButtonConfig button = config.getButtonConfig(selectedControl());
            if (button != null) button.opacity = value;
            if (live != null) live.setElementOpacity(selectedControl(), value);
            oneLabel.setText(percent(R.string.touch_one, value));
        });
        add(column, oneBar, 6);

        add(column, toggle(R.string.touch_haptic, config.haptic, checked -> {
            config.haptic = checked;
            if (checked && live != null) live.pulse(config.hapticStrength);
            save();
            refresh();
        }), 12);
        hapticOptions = group(column);
        numberSlider(hapticOptions, R.string.touch_strength, "%", 0, 100, config.hapticStrength, value -> {
            config.hapticStrength = value;
            if (live != null && value % 10 == 0) live.pulse(value);
        });

        edit = toggle(R.string.touch_edit, config.editEnabled, checked -> {
            config.editEnabled = checked;
            if (live != null) live.setEditMode(checked);
            save();
        });
        add(column, edit, 12);
        add(column, text(R.string.touch_edit_hint, 12, R.color.text_secondary), 0);

        LinearLayout actions = new LinearLayout(this);
        Button reset = button(R.string.touch_reset, R.drawable.button_secondary);
        reset.setOnClickListener(v -> {
            if (live != null) {
                live.resetToDefaults();
                config = live.getConfig();
            } else {
                config.resetToDefaults();
            }
            save();
            build();
        });
        Button done = button(R.string.touch_done, R.drawable.button_primary);
        done.setOnClickListener(v -> finish());
        LinearLayout.LayoutParams half = new LinearLayout.LayoutParams(0, dp(48), 1f);
        half.setMarginEnd(dp(10));
        actions.addView(reset, half);
        actions.addView(done, new LinearLayout.LayoutParams(0, dp(48), 1f));
        add(column, actions, 18);

        ScrollView scroll = new ScrollView(this);
        scroll.addView(column);
        setContentView(scroll);
        refresh();
    }

    @Override
    protected void onPause() {
        save();
        super.onPause();
    }

    private void addVisibility(LinearLayout column) {
        add(column, text(R.string.touch_show, 13, R.color.text_secondary), 16);
        add(column, choice(TouchControlsConfig.SHOW, new int[] {R.string.glyphs_auto, R.string.touch_always, R.string.touch_off},
                config.show, value -> config.show = value), 6);
        offHint = text(R.string.touch_off_hint, 12, R.color.text_secondary);
        add(column, offHint, 4);

        autoOptions = group(column);
        add(autoOptions, toggle(R.string.touch_hide_on_pad, config.hideOnPad, checked -> {
            config.hideOnPad = checked;
            save();
            refresh();
        }), 6);
        reappearOptions = group(autoOptions);
        add(reappearOptions, text(R.string.touch_reappear, 13, R.color.text_secondary), 6);
        add(reappearOptions, choice(TouchControlsConfig.REAPPEAR,
                new int[] {R.string.touch_on_touch, R.string.touch_after_time, R.string.touch_by_shortcut},
                config.reappear, value -> config.reappear = value), 6);
        timeOptions = group(reappearOptions);
        numberSlider(timeOptions, R.string.touch_after_time, " s", 1, TouchControlsConfig.MAX_SECONDS,
                config.reappearSeconds, value -> config.reappearSeconds = value);

        add(column, text(R.string.touch_shortcut, 13, R.color.text_secondary), 16);
        String[] shortcuts = {texts.getString(R.string.touch_none), "Select", "L3 + R3", "Select + R3"};
        add(column, spinner(shortcuts, indexOf(TouchControlsConfig.SHORTCUT, config.shortcut), chosen -> {
            config.shortcut = TouchControlsConfig.SHORTCUT[chosen];
            save();
        }), 6);
    }

    private static void show(View view, boolean shown) {
        view.setVisibility(shown ? View.VISIBLE : View.GONE);
    }

    private void refresh() {
        boolean automatic = TouchControlsConfig.SHOW_AUTO.equals(config.show);
        show(offHint, TouchControlsConfig.SHOW_OFF.equals(config.show));
        show(autoOptions, automatic);
        show(reappearOptions, config.hideOnPad);
        show(timeOptions, TouchControlsConfig.REAPPEAR_TIME.equals(config.reappear));
        show(stickOptions, !isDpad());
        show(hapticOptions, config.haptic);
        modeButton.setText(texts.getString(isDpad() ? R.string.touch_dpad : R.string.touch_analog));
        opacityBar.setProgress(config.globalOpacity);
        opacityLabel.setText(percent(R.string.touch_opacity, config.globalOpacity));
        TouchControlsConfig.ButtonConfig button = config.getButtonConfig(selectedControl());
        int one = live != null ? live.getElementOpacity(selectedControl())
                : button != null ? button.opacity : config.globalOpacity;
        oneBar.setProgress(one);
        refreshing = true;
        oneShown.setChecked(button == null || button.visible);
        refreshing = false;
        oneLabel.setText(percent(R.string.touch_one, one));
    }

    private void save() {
        if (live != null) live.saveConfig();
        config.save(this);
    }

    private boolean isDpad() {
        return TouchControlsConfig.MODE_DPAD.equals(config.layoutMode);
    }

    private int selectedControl() {
        return CONTROL_IDS[Math.max(0, controls.getSelectedItemPosition())];
    }

    private String percent(int label, int opacity) {
        return texts.getString(label, Math.round(opacity * 100f / 255f));
    }

    private void showPreview() {
        preview.removeAllViews();
        for (int id : CONTROL_IDS) {
            android.graphics.Bitmap picture = ButtonLook.picture(this, look.touch, id);
            if (picture == null) continue;
            ImageView view = new ImageView(this);
            view.setImageBitmap(picture);
            LinearLayout.LayoutParams size = new LinearLayout.LayoutParams(0, dp(44), 1f);
            size.setMarginEnd(dp(6));
            preview.addView(view, size);
        }
    }

    // ------------------------------------------------------------------ widgets

    /** Holds options that come and go together. */
    private LinearLayout group(LinearLayout parent) {
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        add(parent, view, 0);
        return view;
    }

    private Switch toggle(int label, boolean on, Consumer<Boolean> changed) {
        Switch view = new Switch(this);
        view.setText(texts.getString(label));
        view.setTextSize(15);
        view.setTextColor(getColor(R.color.text_primary));
        view.setMinHeight(dp(48));
        view.setChecked(on);
        view.setOnCheckedChangeListener((button, checked) -> changed.accept(checked));
        return view;
    }

    private static int indexOf(String[] values, String now) {
        return Math.max(0, Arrays.asList(values).indexOf(now));
    }

    private Spinner choice(String[] values, int[] labels, String now, Consumer<String> changed) {
        String[] entries = new String[labels.length];
        for (int i = 0; i < labels.length; i++) entries[i] = texts.getString(labels[i]);
        return spinner(entries, indexOf(values, now), chosen -> {
            changed.accept(values[chosen]);
            save();
            refresh();
        });
    }

    /** A slider under a label that says its value. */
    private void numberSlider(LinearLayout parent, int label, String unit, int least, int most, int now, IntConsumer changed) {
        TextView caption = text(0, 13, R.color.text_secondary);
        String name = texts.getString(label);
        caption.setText(name + ": " + now + unit);
        add(parent, caption, 12);
        SeekBar bar = slider(most - least, progress -> {
            caption.setText(name + ": " + (progress + least) + unit);
            changed.accept(progress + least);
        });
        bar.setProgress(now - least);
        add(parent, bar, 6);
    }

    private ArrayAdapter<String> names(String[] entries) {
        ArrayAdapter<String> names = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, entries);
        names.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        return names;
    }

    private Spinner spinner(String[] entries, int now, IntConsumer changed) {
        Spinner view = new Spinner(this);
        view.setAdapter(names(entries));
        view.setSelection(now, false);
        view.setMinimumHeight(dp(48));
        view.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            private int last = now;

            @Override
            public void onItemSelected(AdapterView<?> parent, View item, int position, long id) {
                if (position != last) changed.accept(last = position);
            }

            @Override
            public void onNothingSelected(AdapterView<?> parent) {}
        });
        return view;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private void add(LinearLayout parent, View child, int topDp) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        params.topMargin = dp(topDp);
        parent.addView(child, params);
    }

    private TextView text(int label, int sizeSp, int color) {
        TextView view = new TextView(this);
        if (label != 0) view.setText(texts.getString(label));
        view.setTextSize(sizeSp);
        view.setTextColor(getColor(color));
        return view;
    }

    private Button button(int label, int background) {
        Button view = new Button(this);
        if (label != 0) view.setText(texts.getString(label));
        view.setAllCaps(false);
        view.setTextSize(15);
        view.setTextColor(getColor(R.color.text_primary));
        view.setBackgroundResource(background);
        view.setStateListAnimator(null);
        view.setMinHeight(dp(48));
        return view;
    }

    private SeekBar slider(int most, IntConsumer changed) {
        SeekBar bar = new SeekBar(this);
        bar.setMax(most);
        bar.setMinimumHeight(dp(40));
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar seekBar, int progress, boolean fromUser) {
                if (fromUser) changed.accept(progress);
            }

            @Override
            public void onStartTrackingTouch(SeekBar seekBar) {}

            @Override
            public void onStopTrackingTouch(SeekBar seekBar) {
                save();
            }
        });
        return bar;
    }
}
