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

import java.util.Locale;
import java.util.function.IntConsumer;

/**
 * Layout, opacity and position of the on-screen controls. Opened over the game by the HUD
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
            TouchControlsConfig.ID_SUPER
    };

    private Context texts;
    private TouchControlsConfig config;
    /** The live controls when opened over the game, otherwise null. */
    private TouchControlsView live;
    private Button modeButton;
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

        opacityLabel = text(0, 13, R.color.text_secondary);
        add(column, opacityLabel, 16);
        opacityBar = slider(value -> {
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
                        texts.getString(R.string.touch_super)}));
        controls.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> parent, View view, int position, long id) {
                refresh();
            }

            @Override
            public void onNothingSelected(AdapterView<?> parent) {}
        });
        add(column, controls, 6);
        oneBar = slider(value -> {
            TouchControlsConfig.ButtonConfig button = config.getButtonConfig(selectedControl());
            if (button != null) button.opacity = value;
            if (live != null) live.setElementOpacity(selectedControl(), value);
            oneLabel.setText(percent(R.string.touch_one, value));
        });
        add(column, oneBar, 6);

        edit = new Switch(this);
        edit.setText(texts.getString(R.string.touch_edit));
        edit.setTextSize(15);
        edit.setTextColor(getColor(R.color.text_primary));
        edit.setMinHeight(dp(48));
        edit.setChecked(config.editEnabled);
        edit.setOnCheckedChangeListener((view, checked) -> {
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
            edit.setChecked(config.editEnabled);
            save();
            refresh();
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

    private void refresh() {
        modeButton.setText(texts.getString(isDpad() ? R.string.touch_dpad : R.string.touch_analog));
        opacityBar.setProgress(config.globalOpacity);
        opacityLabel.setText(percent(R.string.touch_opacity, config.globalOpacity));
        TouchControlsConfig.ButtonConfig button = config.getButtonConfig(selectedControl());
        int one = live != null ? live.getElementOpacity(selectedControl())
                : button != null ? button.opacity : config.globalOpacity;
        oneBar.setProgress(one);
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

    private SeekBar slider(IntConsumer changed) {
        SeekBar bar = new SeekBar(this);
        bar.setMax(255);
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
