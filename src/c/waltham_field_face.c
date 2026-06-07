#include <pebble.h>

static Window *s_main_window;
static Layer *s_hands_layer;

// Complication Layers
static TextLayer *s_hrm_layer;
static TextLayer *s_date_layer;
static TextLayer *s_battery_layer;

// Dial + Icons
static GBitmap *s_dial_bitmap;
static BitmapLayer *s_dial_layer;

static GBitmap *s_heart_icon;
static BitmapLayer *s_heart_layer;

static GBitmap *s_night_cap_bitmap;
static BitmapLayer *s_night_cap_layer;

// State
static char s_hrm_buffer[8];
static char s_date_buffer[6];
static char s_batt_buffer[8];

static bool s_night_mode = false;


// ---------- NIGHT MODE ----------

static bool should_use_night_mode(struct tm *t) {
  // Force day mode while tuning layout.
  return false;

  // Later, restore this:
  // int hour = t->tm_hour;
  // return hour >= 20 || hour < 7;
}

static void apply_night_mode(bool enabled) {
  s_night_mode = enabled;

  // Keep night overlay hidden for now because it was darkening the dial.
  if (s_night_cap_layer) {
    layer_set_hidden(bitmap_layer_get_layer(s_night_cap_layer), true);
  }

  GColor main_text_color;
  GColor date_bg_color;
  GColor date_text_color;

  if (enabled) {
    main_text_color = GColorLightGray;
    date_bg_color = GColorBlack;
    date_text_color = GColorMintGreen;
  } else {
    main_text_color = GColorBlack;
    date_bg_color = GColorWhite;
    date_text_color = GColorBlack;
  }

  text_layer_set_text_color(s_hrm_layer, main_text_color);
  text_layer_set_text_color(s_battery_layer, main_text_color);

  text_layer_set_background_color(s_date_layer, date_bg_color);
  text_layer_set_text_color(s_date_layer, date_text_color);

  layer_mark_dirty(s_hands_layer);
}


// ---------- HEART RATE ----------

static void update_heart_rate() {
  HealthServiceAccessibilityMask hr_mask =
    health_service_metric_accessible(
      HealthMetricHeartRateBPM,
      time(NULL),
      time(NULL)
    );

  if (hr_mask & HealthServiceAccessibilityMaskAvailable) {
    HealthValue hrm_val =
      health_service_peek_current_value(HealthMetricHeartRateBPM);

    if (hrm_val > 0) {
      snprintf(s_hrm_buffer, sizeof(s_hrm_buffer), "%d", (int)hrm_val);
      text_layer_set_text(s_hrm_layer, s_hrm_buffer);
    } else {
      text_layer_set_text(s_hrm_layer, "--");
    }
  } else {
    text_layer_set_text(s_hrm_layer, "--");
  }
}

static void health_handler(HealthEventType event, void *context) {
  if (event == HealthEventHeartRateUpdate) {
    update_heart_rate();
  }
}


// ---------- BATTERY ----------

static void battery_callback(BatteryChargeState state) {
  snprintf(s_batt_buffer, sizeof(s_batt_buffer), "%d%%", state.charge_percent);
  text_layer_set_text(s_battery_layer, s_batt_buffer);
}


// ---------- HANDS ----------

static void hands_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  GPoint center = grect_center_point(&bounds);

  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  const int16_t hour_hand_length = 50;
  const int16_t minute_hand_length = 75;
  const int16_t subdial_hand_length = 16;

  // Tune this later after dial placement is final.
  const GPoint subdial_center = GPoint(102, 179);

  int32_t angle_hour =
    TRIG_MAX_ANGLE * ((t->tm_hour % 12) * 60 + t->tm_min) / 720;

  int32_t angle_minute =
    TRIG_MAX_ANGLE * t->tm_min / 60;

  int32_t angle_second =
    TRIG_MAX_ANGLE * t->tm_sec / 60;

  GColor lume_color = GColorMintGreen;
  GColor outline_color = GColorBlack;

  // Small seconds hand
  GPoint sub_end = GPoint(
    subdial_center.x + sin_lookup(angle_second) * subdial_hand_length / TRIG_MAX_RATIO,
    subdial_center.y - cos_lookup(angle_second) * subdial_hand_length / TRIG_MAX_RATIO
  );

  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_line(ctx, subdial_center, sub_end);

  // Minute hand
  GPoint min_end = GPoint(
    center.x + sin_lookup(angle_minute) * minute_hand_length / TRIG_MAX_RATIO,
    center.y - cos_lookup(angle_minute) * minute_hand_length / TRIG_MAX_RATIO
  );

  graphics_context_set_stroke_color(ctx, outline_color);
  graphics_context_set_stroke_width(ctx, 6);
  graphics_draw_line(ctx, center, min_end);

  graphics_context_set_stroke_color(ctx, lume_color);
  graphics_context_set_stroke_width(ctx, 3);
  graphics_draw_line(ctx, center, min_end);

  // Hour hand
  GPoint hour_end = GPoint(
    center.x + sin_lookup(angle_hour) * hour_hand_length / TRIG_MAX_RATIO,
    center.y - cos_lookup(angle_hour) * hour_hand_length / TRIG_MAX_RATIO
  );

  graphics_context_set_stroke_color(ctx, outline_color);
  graphics_context_set_stroke_width(ctx, 8);
  graphics_draw_line(ctx, center, hour_end);

  graphics_context_set_stroke_color(ctx, lume_color);
  graphics_context_set_stroke_width(ctx, 4);
  graphics_draw_line(ctx, center, hour_end);

  // Pin cap
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_circle(ctx, center, 5);

  graphics_context_set_fill_color(ctx, lume_color);
  graphics_fill_circle(ctx, center, 2);
}


// ---------- TIME ----------

static void update_time() {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  snprintf(s_date_buffer, sizeof(s_date_buffer), "%d", t->tm_mday);
  text_layer_set_text(s_date_layer, s_date_buffer);

  bool should_be_night = should_use_night_mode(t);

  if (should_be_night != s_night_mode) {
    apply_night_mode(should_be_night);
  }

  layer_mark_dirty(s_hands_layer);
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  update_time();

  if (units_changed & MINUTE_UNIT) {
    update_heart_rate();
  }
}


// ---------- WINDOW ----------

static void main_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);

  // Background dial
  s_dial_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_DIAL);
  s_dial_layer = bitmap_layer_create(bounds);
  bitmap_layer_set_bitmap(s_dial_layer, s_dial_bitmap);

  // Do NOT set compositing mode on the dial.
  layer_add_child(window_layer, bitmap_layer_get_layer(s_dial_layer));

  // Night overlay: loaded but hidden for now
  s_night_cap_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_NIGHT_CAP);
  s_night_cap_layer = bitmap_layer_create(bounds);
  bitmap_layer_set_bitmap(s_night_cap_layer, s_night_cap_bitmap);
  bitmap_layer_set_compositing_mode(s_night_cap_layer, GCompOpSet);
  layer_add_child(window_layer, bitmap_layer_get_layer(s_night_cap_layer));
  layer_set_hidden(bitmap_layer_get_layer(s_night_cap_layer), true);

  // Heart icon
  s_heart_icon = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_HEART);
  s_heart_layer = bitmap_layer_create(GRect(6, 10, 12, 12));
  bitmap_layer_set_bitmap(s_heart_layer, s_heart_icon);
  bitmap_layer_set_compositing_mode(s_heart_layer, GCompOpSet);
  layer_add_child(window_layer, bitmap_layer_get_layer(s_heart_layer));

  // Heart Rate background card
Layer *hr_bg = layer_create(GRect(2, 2, 62, 24));
layer_set_frame(hr_bg, GRect(2, 2, 62, 24));
layer_add_child(window_layer, hr_bg);

// HRM
s_hrm_layer = text_layer_create(GRect(19, 3, 20, 20));
text_layer_set_background_color(s_hrm_layer, GColorWhite);
text_layer_set_text_color(s_hrm_layer, GColorBlack);
text_layer_set_font(s_hrm_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
layer_add_child(window_layer, text_layer_get_layer(s_hrm_layer));

// Battery background card
Layer *bat_bg = layer_create(GRect(bounds.size.w -  48, 8, 42, 14));
layer_set_frame(bat_bg, GRect(bounds.size.w - 58, 2, 56, 24));
layer_add_child(window_layer, bat_bg);

// Battery
s_battery_layer = text_layer_create(GRect(bounds.size.w - 35, 3, 30, 20));
text_layer_set_background_color(s_battery_layer, GColorWhite);
text_layer_set_text_color(s_battery_layer, GColorBlack);
text_layer_set_text_alignment(s_battery_layer, GTextAlignmentRight);
text_layer_set_font(s_battery_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
layer_add_child(window_layer, text_layer_get_layer(s_battery_layer));

  // Date window
  s_date_layer = text_layer_create(GRect(155, 170, 20, 20));
  text_layer_set_background_color(s_date_layer, GColorWhite);
  text_layer_set_text_color(s_date_layer, GColorBlack);
  text_layer_set_text_alignment(s_date_layer, GTextAlignmentCenter);
  text_layer_set_font(s_date_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  layer_add_child(window_layer, text_layer_get_layer(s_date_layer));

  // Hands
  s_hands_layer = layer_create(bounds);
  layer_set_update_proc(s_hands_layer, hands_update_proc);
  layer_add_child(window_layer, s_hands_layer);

  update_time();
  apply_night_mode(should_use_night_mode(localtime(&(time_t){time(NULL)})));
  update_heart_rate();
  battery_callback(battery_state_service_peek());
}

static void main_window_unload(Window *window) {
  text_layer_destroy(s_hrm_layer);
  text_layer_destroy(s_date_layer);
  text_layer_destroy(s_battery_layer);

  layer_destroy(s_hands_layer);

  bitmap_layer_destroy(s_dial_layer);
  gbitmap_destroy(s_dial_bitmap);

  bitmap_layer_destroy(s_heart_layer);
  gbitmap_destroy(s_heart_icon);

  bitmap_layer_destroy(s_night_cap_layer);
  gbitmap_destroy(s_night_cap_bitmap);
}


// ---------- APP ----------

static void init() {
  s_main_window = window_create();

  window_set_background_color(s_main_window, GColorWhite);

  window_set_window_handlers(s_main_window, (WindowHandlers) {
    .load = main_window_load,
    .unload = main_window_unload
  });

  window_stack_push(s_main_window, true);

  tick_timer_service_subscribe(SECOND_UNIT, tick_handler);

  battery_state_service_subscribe(battery_callback);

  if (!health_service_events_subscribe(health_handler, NULL)) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Health subscription failed.");
  }
}

static void deinit() {
  health_service_events_unsubscribe();
  battery_state_service_unsubscribe();
  tick_timer_service_unsubscribe();
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}