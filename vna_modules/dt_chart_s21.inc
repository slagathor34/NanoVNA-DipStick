// Through (S21) chart: gain in dB across the sweep, with the marker. #included by dt_screens.c and
// by dt_screens_land.c (F V2 Rev.D only), so that each layout draws it with its own chart frame.
// m->ca[] holds the gain in dB. The scale is in steps of 10 or 20 dB and always holds the trace.
static int s21_chart_y(float v, float top, float bottom) {
  if (!(v < top)) v = top;                            // also catches NaN
  if (v < bottom) v = bottom;
  return DT_CHART_PY + (int)((top - v) * (DT_CHART_PH - 1) / (top - bottom));
}
static void build_s21_chart(const dt_model_t *m) {
  chart_frame(m);
  float hi = 0, lo = -40;                             // with nothing measured yet: 0 to -40 dB
  if (m->chart_n >= 2) {
    hi = lo = m->ca[0];
    for (int i = 1; i < m->chart_n; i++) { if (m->ca[i] > hi) hi = m->ca[i]; if (m->ca[i] < lo) lo = m->ca[i]; }
  }
  float top = ceilf(hi / 10.0f) * 10.0f;
  if (top < 0 && top > -10.5f) top = 0;               // a trace just under 0 dB keeps the 0 dB line on the chart
  float step = top - lo <= 40.0f ? 10.0f : 20.0f;
  int steps = (int)ceilf((top - lo) / step);
  if (steps < 4) steps = 4;
  if (steps > 6) steps = 6;                           // 120 dB at most; anything lower sits on the bottom line
  float bottom = top - step * (float)steps;
  for (int k = 0; k <= steps; k++) {
    float v = top - step * (float)k;
    int y = s21_chart_y(v, top, bottom);
    if (k && k < steps) {
      if (v == 0) dt_hdash(DT_CHART_PX, y, DT_CHART_PW, 1, 4, 3, T->two_line);
      else dt_hline(DT_CHART_PX, y, DT_CHART_PW, 1, T->rule);
    }
    char b[12], *p = b;
    if (v < 0) { p = cat(p, MINUS); v = -v; }
    p = dt_fmt_uint(p, (uint32_t)(v + 0.5f)); cat(p, " dB");
    dt_text(DT_CHART_PX + 4, k == steps ? y - 15 : y + 2, &dt_font_small, T->muted, DT_LEFT, dt_strdup(b));
  }
  if (m->chart_n >= 2) {
    for (int i = 0; i < m->chart_n; i++) { dt_pts[2 * i] = (int16_t)chart_x(m, i); dt_pts[2 * i + 1] = (int16_t)s21_chart_y(m->ca[i], top, bottom); }
    dt_polyline(dt_pts, m->chart_n, 2, T->trace_color);
  }
  chart_marker(m);
}
