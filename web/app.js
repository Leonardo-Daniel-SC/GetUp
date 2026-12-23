(() => {
  "use strict";

  const POLL_MS = 1500;
  const FULL_SYNC_EVERY = 4; // /api/cache e /api/history a cada ~6s ou apos salvar
  const EXIT_REQUIRED_MS = 5000;
  const RELAPSE_REQUIRED_MS = 120000;
  const STATE_DESCRIPTIONS = {
    IDLE: "Alarme desativado ou aguardando um dia/horário válido.",
    ARMED: "Alarme armado para hoje. Aguardando o minuto exato.",
    RINGING: "Buzzer ativo! Saia da cama para iniciar a confirmação de 5s.",
    EXIT_CONFIRMATION: "Contando 5 segundos contínuos fora da cama. Voltar zera o contador.",
    DISMISSED: "Despertar confirmado! Vigiando por 2 min caso você volte para a cama."
  };

  let apiBase = localStorage.getItem("getup_api_base") || "";
  let demoMode = false;
  let pollTimer = null;
  let pollInFlight = false;
  let pollTick = 0;
  let consecutiveFailures = 0;
  let selectedDays = new Set([1, 2, 3, 4, 5]);
  let formDirty = false;
  let toastTimer = null;

  // Dados locais usados SOMENTE se o ESP32 nao estiver acessivel (preview/demo)
  const demoState = {
    cacheRevision: 1,
    invalidationMs: 12,
    config: {
      alarmEnabled: true,
      alarmHour: 7,
      alarmMinute: 0,
      daysOfWeek: [1, 2, 3, 4, 5],
      sleepWindowStartHour: 23,
      sleepWindowStartMinute: 0,
      sleepWindowEndHour: 7,
      sleepWindowEndMinute: 30,
      pressureOn: 3700,
      pressureOff: 3699,
      gmtOffsetSec: -10800
    },
    summary: {
      date: todayIso(),
      alarmTime: "07:00",
      alarmEnabled: true,
      windowStart: "23:00",
      windowEnd: "07:30",
      timeInBedMin: 462,
      outOfBedCount: 2,
      movementEvents: 17,
      alarmTriggeredAt: "07:00:00",
      alarmDismissedAt: "07:00:21",
      wakeLatencySec: 21,
      falseExitAttempts: 1,
      status: "completed"
    },
    timeline: [
      { t: "23:00", occ: 65, mov: 2 }, { t: "23:15", occ: 100, mov: 1 },
      { t: "23:30", occ: 100, mov: 0 }, { t: "23:45", occ: 100, mov: 1 },
      { t: "00:00", occ: 100, mov: 0 }, { t: "00:30", occ: 100, mov: 0 },
      { t: "01:00", occ: 100, mov: 2 }, { t: "01:30", occ: 100, mov: 0 },
      { t: "02:00", occ: 80, mov: 3 },  { t: "02:30", occ: 100, mov: 0 },
      { t: "03:00", occ: 100, mov: 1 }, { t: "03:30", occ: 100, mov: 0 },
      { t: "04:00", occ: 100, mov: 1 }, { t: "04:30", occ: 100, mov: 0 },
      { t: "05:00", occ: 100, mov: 2 }, { t: "05:30", occ: 100, mov: 1 },
      { t: "06:00", occ: 88, mov: 2 },  { t: "06:30", occ: 100, mov: 1 },
      { t: "07:00", occ: 25, mov: 2 }
    ],
    history: [
      { date: offsetDateIso(-2), windowStart: "23:00", windowEnd: "07:30", timeInBedMin: 448, outOfBedCount: 1, movementEvents: 14, wakeLatencySec: 11, falseExitAttempts: 0, status: "completed", alarmTime: "07:00", alarmEnabled: true, alarmTriggeredAt: "07:00:00", alarmDismissedAt: "07:00:11" },
      { date: offsetDateIso(-1), windowStart: "23:15", windowEnd: "07:30", timeInBedMin: 432, outOfBedCount: 2, movementEvents: 21, wakeLatencySec: 28, falseExitAttempts: 1, status: "completed", alarmTime: "07:00", alarmEnabled: true, alarmTriggeredAt: "07:00:00", alarmDismissedAt: "07:00:28" }
    ]
  };

  const DEMO_STORAGE_KEY = "getup_demo_state";

  function loadPersistedDemoState() {
    try {
      const raw = localStorage.getItem(DEMO_STORAGE_KEY);
      if (!raw) return;
      const saved = JSON.parse(raw);
      if (saved && typeof saved === "object") {
        if (saved.config && typeof saved.config === "object") {
          Object.assign(demoState.config, saved.config);
        }
        if (Number.isFinite(saved.cacheRevision)) {
          demoState.cacheRevision = saved.cacheRevision;
        }
        if (Number.isFinite(saved.invalidationMs)) {
          demoState.invalidationMs = saved.invalidationMs;
        }
        demoState.summary.alarmTime = `${pad2(demoState.config.alarmHour)}:${pad2(demoState.config.alarmMinute)}`;
        demoState.summary.alarmEnabled = Boolean(demoState.config.alarmEnabled);
        demoState.summary.windowStart = `${pad2(demoState.config.sleepWindowStartHour)}:${pad2(demoState.config.sleepWindowStartMinute)}`;
        demoState.summary.windowEnd = `${pad2(demoState.config.sleepWindowEndHour)}:${pad2(demoState.config.sleepWindowEndMinute)}`;
      }
    } catch (_) {}
  }

  function persistDemoState() {
    try {
      localStorage.setItem(DEMO_STORAGE_KEY, JSON.stringify({
        cacheRevision: demoState.cacheRevision,
        invalidationMs: demoState.invalidationMs,
        config: demoState.config
      }));
    } catch (_) {}
  }

  const el = (id) => document.getElementById(id);

  function pad2(n) {
    return String(n).padStart(2, "0");
  }

  function todayIso() {
    const d = new Date();
    return `${d.getFullYear()}-${pad2(d.getMonth() + 1)}-${pad2(d.getDate())}`;
  }

  function offsetDateIso(offsetDays) {
    const d = new Date();
    d.setDate(d.getDate() + offsetDays);
    return `${d.getFullYear()}-${pad2(d.getMonth() + 1)}-${pad2(d.getDate())}`;
  }

  function formatMinutes(totalMin) {
    const mins = Math.max(0, Math.round(Number(totalMin) || 0));
    const h = Math.floor(mins / 60);
    const m = mins % 60;
    return `${h}h ${pad2(m)}m`;
  }

  function timeStringToParts(str) {
    const [h, m] = (str || "00:00").split(":").map((v) => parseInt(v, 10));
    return { hour: Number.isFinite(h) ? h : 0, minute: Number.isFinite(m) ? m : 0 };
  }

  function showToast(msg, isError = false) {
    const toast = el("toast");
    toast.textContent = msg;
    toast.classList.toggle("is-error", isError);
    toast.classList.remove("hidden");
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => toast.classList.add("hidden"), 3200);
  }

  function buildUrl(path) {
    const clean = apiBase.replace(/\/+$/, "");
    return clean ? `${clean}${path}` : path;
  }

  async function apiFetch(path, options = {}) {
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), 6000);
    const hasBody = options.body !== undefined && options.body !== null;
    const headers = { ...(options.headers || {}) };
    // Evita preflight CORS (OPTIONS) em requisicoes GET para o WebServer single-thread do ESP32
    if (hasBody && !headers["Content-Type"]) {
      headers["Content-Type"] = "application/json";
    }
    try {
      const resp = await fetch(buildUrl(path), {
        ...options,
        signal: controller.signal,
        headers
      });
      clearTimeout(timeout);
      if (!resp.ok) {
        let detail = `HTTP ${resp.status}`;
        try {
          const errBody = await resp.json();
          if (errBody.detail) detail = errBody.detail;
        } catch (_) {}
        throw new Error(detail);
      }
      return resp;
    } catch (err) {
      clearTimeout(timeout);
      throw err;
    }
  }

  function updateConnectionUi(errorText = "") {
    const pill = el("connPill");
    const banner = el("demoBanner");
    if (demoMode) {
      pill.textContent = "Simulação";
      pill.classList.add("is-demo");
      banner.classList.remove("hidden");
      const target = buildUrl("/api/status");
      el("demoBannerMsg").textContent = errorText
        ? `Sem resposta de ${target} (${errorText}). No Wokwi use http://localhost:8180.`
        : `ESP32 não detectado em ${target}. No Wokwi use http://localhost:8180.`;
    } else {
      pill.textContent = "ESP32 Online";
      pill.classList.remove("is-demo");
      banner.classList.add("hidden");
    }
  }

  function renderDayChips() {
    el("daysGroup").querySelectorAll(".day-chip").forEach((btn) => {
      const day = parseInt(btn.dataset.day, 10);
      btn.setAttribute("aria-pressed", selectedDays.has(day) ? "true" : "false");
    });
  }

  function updateOvernightTag() {
    const s = timeStringToParts(el("windowStart").value);
    const e = timeStringToParts(el("windowEnd").value);
    const startMin = s.hour * 60 + s.minute;
    const endMin = e.hour * 60 + e.minute;
    const tag = el("overnightTag");
    if (startMin === endMin) {
      tag.textContent = "24 horas";
    } else if (startMin > endMin) {
      tag.textContent = "Cruza 00:00";
    } else {
      tag.textContent = "Mesmo dia";
    }
  }

  function applyConfigToForm(cfg) {
    if (!cfg || formDirty) return;
    el("alarmEnabled").checked = Boolean(cfg.alarmEnabled);
    el("alarmTime").value = `${pad2(cfg.alarmHour)}:${pad2(cfg.alarmMinute)}`;
    selectedDays = new Set(Array.isArray(cfg.daysOfWeek) ? cfg.daysOfWeek : []);
    renderDayChips();
    el("windowStart").value = `${pad2(cfg.sleepWindowStartHour)}:${pad2(cfg.sleepWindowStartMinute)}`;
    el("windowEnd").value = `${pad2(cfg.sleepWindowEndHour)}:${pad2(cfg.sleepWindowEndMinute)}`;
    updateOvernightTag();
  }

  function renderStatus(status) {
    el("currentDateLabel").textContent = status.ntpSynced
      ? `${status.currentDate} • NTP`
      : `${status.currentDate} • relógio local`;
    el("currentTimeLabel").textContent = status.currentTime || "--:--:--";

    const badge = el("fsmBadge");
    const st = status.fsmState || "IDLE";
    badge.textContent = st;
    badge.className = `state-badge state-${st}`;
    el("fsmDescription").textContent = STATE_DESCRIPTIONS[st] || "";

    const occupied = Boolean(status.sensor?.occupied);
    el("bedIndicator").textContent = occupied ? "Cama: Ocupada" : "Cama: Livre";
    el("sensorValueLabel").textContent = status.sensor ? `${status.sensor.filtered}` : "--";
    el("falseExitLabel").textContent = String(status.falseExitAttempts ?? 0);
    el("buzzerLabel").textContent = status.buzzerActive ? "ATIVO" : "Desligado";
    el("historyCountLabel").textContent = `${status.historyDaysCount ?? 0} / 7d`;
    el("cacheRevLabel").textContent = `Cache rev #${status.cacheRevision ?? 0}`;
    el("cacheLatencyLabel").textContent = `${status.lastInvalidationMs ?? 0} ms`;
    el("wifiFooterLabel").textContent = status.ip
      ? `${status.wifiMode || "Wi-Fi"} • ${status.ip}`
      : "Modo simulação local";

    const exitPanel = el("exitPanel");
    if (st === "EXIT_CONFIRMATION") {
      exitPanel.classList.remove("hidden");
      const req = status.exitRequiredMs || EXIT_REQUIRED_MS;
      const elapsed = Math.min(req, Math.max(0, status.exitElapsedMs || 0));
      const pct = (elapsed / req) * 100;
      el("exitTimerText").textContent = `${(elapsed / 1000).toFixed(1)}s / ${(req / 1000).toFixed(1)}s`;
      el("exitProgressFill").style.width = `${pct.toFixed(1)}%`;
      el("exitProgressBar").setAttribute("aria-valuenow", (elapsed / 1000).toFixed(1));
    } else {
      exitPanel.classList.add("hidden");
    }

    const guardPanel = el("guardPanel");
    if (st === "DISMISSED" && (status.relapseRemainingMs ?? 0) > 0) {
      guardPanel.classList.remove("hidden");
      const req = status.relapseRequiredMs || RELAPSE_REQUIRED_MS;
      const rem = Math.min(req, Math.max(0, status.relapseRemainingMs || 0));
      const remSec = Math.ceil(rem / 1000);
      const mm = pad2(Math.floor(remSec / 60));
      const ss = pad2(remSec % 60);
      el("guardTimerText").textContent = `${mm}:${ss}`;
      el("guardProgressFill").style.width = `${((rem / req) * 100).toFixed(1)}%`;
      el("guardProgressBar").setAttribute("aria-valuenow", String(remSec));
    } else {
      guardPanel.classList.add("hidden");
    }
  }

  function renderSummary(summary) {
    if (!summary) return;
    el("summaryDateHint").textContent = `${summary.date} • janela ${summary.windowStart} → ${summary.windowEnd}`;
    el("summaryStatusTag").textContent = summary.status || "pending";
    el("kpiTimeInBed").textContent = formatMinutes(summary.timeInBedMin);
    el("kpiMovements").textContent = String(summary.movementEvents ?? 0);
    el("kpiOutOfBed").textContent = String(summary.outOfBedCount ?? 0);
    el("kpiWakeLatency").textContent = summary.alarmDismissedAt
      ? `${summary.wakeLatencySec ?? 0}s`
      : "--";
    el("kpiTriggeredAt").textContent = summary.alarmTriggeredAt || "--";
    el("kpiDismissedAt").textContent = summary.alarmDismissedAt || "--";
    el("kpiFalseExits").textContent = String(summary.falseExitAttempts ?? 0);
  }

  function renderTimeline(points) {
    const container = el("timelineChart");
    if (!Array.isArray(points) || points.length === 0) {
      container.innerHTML = `<div class="chart-empty">Sem amostras ainda para a janela configurada.</div>`;
      return;
    }

    const w = Math.max(520, points.length * 28);
    const h = 158;
    const padL = 30;
    const padR = 12;
    const padT = 14;
    const padB = 28;
    const plotW = w - padL - padR;
    const plotH = h - padT - padB;
    const maxMov = Math.max(3, ...points.map((p) => Number(p.mov) || 0));

    const xAt = (i) =>
      points.length === 1 ? padL + plotW / 2 : padL + (i / (points.length - 1)) * plotW;
    const yOcc = (occ) => padT + plotH - (Math.min(100, Math.max(0, occ)) / 100) * plotH;

    const linePts = points.map((p, i) => `${xAt(i).toFixed(1)},${yOcc(p.occ).toFixed(1)}`).join(" ");
    const areaPts = `${padL},${padT + plotH} ${linePts} ${xAt(points.length - 1).toFixed(1)},${padT + plotH}`;

    const bars = points
      .map((p, i) => {
        const mov = Number(p.mov) || 0;
        if (mov <= 0) return "";
        const bh = (mov / maxMov) * (plotH * 0.55);
        const bx = xAt(i) - 3;
        const by = padT + plotH - bh;
        return `<rect x="${bx.toFixed(1)}" y="${by.toFixed(1)}" width="6" height="${bh.toFixed(1)}" rx="2" fill="#f59e0b" opacity="0.82"><title>${p.t} • ${mov} mov.</title></rect>`;
      })
      .join("");

    const labelStep = Math.max(1, Math.ceil(points.length / 8));
    const labels = points
      .map((p, i) => {
        if (i % labelStep !== 0 && i !== points.length - 1) return "";
        return `<text x="${xAt(i).toFixed(1)}" y="${h - 8}" text-anchor="middle" fill="#94a3b8" font-size="10">${p.t}</text>`;
      })
      .join("");

    container.innerHTML = `
      <svg viewBox="0 0 ${w} ${h}" width="100%" height="${h}" role="img" aria-label="Gráfico de ocupação e movimentação na cama">
        <defs>
          <linearGradient id="occFill" x1="0" y1="0" x2="0" y2="1">
            <stop offset="0%" stop-color="#38bdf8" stop-opacity="0.45"/>
            <stop offset="100%" stop-color="#38bdf8" stop-opacity="0.03"/>
          </linearGradient>
        </defs>
        <line x1="${padL}" y1="${padT}" x2="${w - padR}" y2="${padT}" stroke="rgba(148,163,184,0.16)" stroke-dasharray="3,3"/>
        <line x1="${padL}" y1="${padT + plotH / 2}" x2="${w - padR}" y2="${padT + plotH / 2}" stroke="rgba(148,163,184,0.12)" stroke-dasharray="3,3"/>
        <line x1="${padL}" y1="${padT + plotH}" x2="${w - padR}" y2="${padT + plotH}" stroke="rgba(148,163,184,0.28)"/>
        <text x="4" y="${padT + 4}" fill="#94a3b8" font-size="9">100%</text>
        <text x="8" y="${padT + plotH / 2 + 3}" fill="#94a3b8" font-size="9">50%</text>
        <text x="12" y="${padT + plotH + 3}" fill="#94a3b8" font-size="9">0%</text>
        <polygon points="${areaPts}" fill="url(#occFill)"/>
        <polyline points="${linePts}" fill="none" stroke="#38bdf8" stroke-width="2.2" stroke-linejoin="round" stroke-linecap="round"/>
        ${bars}
        ${labels}
      </svg>`;
  }

  function renderHistory(days) {
    const list = el("historyList");
    if (!Array.isArray(days) || days.length === 0) {
      list.innerHTML = `<div class="history-empty">Nenhum dia arquivado ainda.</div>`;
      return;
    }

    list.innerHTML = [...days]
      .reverse()
      .map((d) => `
        <article class="history-item">
          <strong>${d.date}</strong>
          <span class="tag">${d.status || "completed"}</span>
          <div class="history-meta">
            <span>Cama: ${formatMinutes(d.timeInBedMin)}</span>
            <span>Mov.: ${d.movementEvents ?? 0}</span>
            <span>Saídas: ${d.outOfBedCount ?? 0}</span>
            <span>Despertar: ${d.wakeLatencySec ?? 0}s</span>
            <span>&lt;5s: ${d.falseExitAttempts ?? 0}</span>
          </div>
        </article>
      `)
      .join("");
  }

  function getDemoStatus() {
    const now = new Date();
    const c = demoState.config;
    const isToday = c.daysOfWeek.includes(now.getDay());
    const st = c.alarmEnabled && isToday ? "ARMED" : "IDLE";
    return {
      currentDate: todayIso(),
      currentTime: `${pad2(now.getHours())}:${pad2(now.getMinutes())}:${pad2(now.getSeconds())}`,
      ntpSynced: false,
      fsmState: st,
      exitElapsedMs: 0,
      exitRequiredMs: EXIT_REQUIRED_MS,
      falseExitAttempts: demoState.summary.falseExitAttempts,
      buzzerActive: false,
      sensor: { filtered: 3850, occupied: true },
      cacheRevision: demoState.cacheRevision,
      lastInvalidationMs: demoState.invalidationMs,
      historyDaysCount: demoState.history.length,
      wifiMode: "DEMO",
      ip: ""
    };
  }

  async function refreshAll(forceFull = false) {
    if (pollInFlight) return;
    pollInFlight = true;
    const doFull = forceFull || (pollTick % FULL_SYNC_EVERY === 0);
    pollTick += 1;

    try {
      // Requisicoes sequenciais para nao sobrecarregar o WebServer single-thread do ESP32
      const statusRes = await apiFetch("/api/status");
      const status = await statusRes.json();

      consecutiveFailures = 0;
      demoMode = false;
      updateConnectionUi();
      renderStatus(status);

      if (doFull) {
        const cacheRes = await apiFetch("/api/cache");
        const cache = await cacheRes.json();
        applyConfigToForm(cache.config);
        renderSummary(cache.summary);
        renderTimeline(cache.timeline);

        const historyRes = await apiFetch("/api/history");
        const history = await historyRes.json();
        renderHistory(history.days);
      }
    } catch (err) {
      consecutiveFailures += 1;
      const errMsg = err?.name === "AbortError" ? "timeout" : (err?.message || "falha de rede");
      // Nao cai para simulacao na primeira oscilacao de rede enquanto conectado ao ESP32
      if (demoMode || consecutiveFailures >= 2) {
        demoMode = true;
        updateConnectionUi(errMsg);
        renderStatus(getDemoStatus());
        applyConfigToForm(demoState.config);
        renderSummary(demoState.summary);
        renderTimeline(demoState.timeline);
        renderHistory(demoState.history);
      }
    } finally {
      pollInFlight = false;
    }
  }

  async function savePatch(endpoint, patch, successPrefix) {
    const t0 = performance.now();
    if (demoMode) {
      Object.assign(demoState.config, patch);
      demoState.cacheRevision += 1;
      demoState.invalidationMs = Math.max(1, Math.round(performance.now() - t0 + 8));
      demoState.summary.alarmTime = `${pad2(demoState.config.alarmHour)}:${pad2(demoState.config.alarmMinute)}`;
      demoState.summary.alarmEnabled = demoState.config.alarmEnabled;
      demoState.summary.windowStart = `${pad2(demoState.config.sleepWindowStartHour)}:${pad2(demoState.config.sleepWindowStartMinute)}`;
      demoState.summary.windowEnd = `${pad2(demoState.config.sleepWindowEndHour)}:${pad2(demoState.config.sleepWindowEndMinute)}`;
      persistDemoState();
      formDirty = false;
      renderStatus(getDemoStatus());
      renderSummary(demoState.summary);
      showToast(`${successPrefix} (simulação • rev #${demoState.cacheRevision})`);
      return;
    }

    try {
      const res = await apiFetch(endpoint, {
        method: "PUT",
        body: JSON.stringify(patch)
      });
      const data = await res.json();
      formDirty = false;
      applyConfigToForm(data.config);
      showToast(`${successPrefix} (cache rev #${data.cacheRevision} em ${data.invalidationMs} ms)`);
      refreshAll(true);
    } catch (err) {
      showToast(`Erro ao salvar: ${err.message}`, true);
    }
  }

  function downloadDemoCsv() {
    const header = "date,alarm_time,alarm_enabled,window_start,window_end,time_in_bed_min,out_of_bed_count,movement_events,alarm_triggered_at,alarm_dismissed_at,wake_latency_sec,false_exit_attempts,status";
    const rows = [...demoState.history, demoState.summary].slice(-7).map((s) =>
      [
        s.date, s.alarmTime, s.alarmEnabled, s.windowStart, s.windowEnd,
        s.timeInBedMin, s.outOfBedCount, s.movementEvents,
        s.alarmTriggeredAt, s.alarmDismissedAt, s.wakeLatencySec,
        s.falseExitAttempts, s.status
      ].join(",")
    );
    const blob = new Blob([[header, ...rows].join("\n") + "\n"], { type: "text/csv;charset=utf-8" });
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = "getup-historico-7d.csv";
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
  }

  // Bindings de interface
  el("daysGroup").addEventListener("click", (ev) => {
    const btn = ev.target.closest(".day-chip");
    if (!btn) return;
    const day = parseInt(btn.dataset.day, 10);
    if (selectedDays.has(day)) selectedDays.delete(day);
    else selectedDays.add(day);
    formDirty = true;
    renderDayChips();
  });

  ["alarmTime", "windowStart", "windowEnd"].forEach((id) => {
    el(id).addEventListener("input", () => {
      formDirty = true;
      updateOvernightTag();
    });
  });

  // Alternar o switch de alarme salva imediatamente para refletir na FSM sem atraso
  el("alarmEnabled").addEventListener("change", () => {
    const enabled = el("alarmEnabled").checked;
    const { hour, minute } = timeStringToParts(el("alarmTime").value);
    const days = Array.from(selectedDays).sort((a, b) => a - b);
    savePatch(
      "/api/alarm",
      {
        alarmEnabled: enabled,
        alarmHour: hour,
        alarmMinute: minute,
        daysOfWeek: days
      },
      enabled ? "Alarme ativado" : "Alarme desativado"
    );
  });

  el("alarmForm").addEventListener("submit", (ev) => {
    ev.preventDefault();
    const { hour, minute } = timeStringToParts(el("alarmTime").value);
    const days = Array.from(selectedDays).sort((a, b) => a - b);
    savePatch(
      "/api/alarm",
      {
        alarmEnabled: el("alarmEnabled").checked,
        alarmHour: hour,
        alarmMinute: minute,
        daysOfWeek: days
      },
      "Alarme salvo"
    );
  });

  el("windowForm").addEventListener("submit", (ev) => {
    ev.preventDefault();
    const start = timeStringToParts(el("windowStart").value);
    const end = timeStringToParts(el("windowEnd").value);
    savePatch(
      "/api/sleep-window",
      {
        sleepWindowStartHour: start.hour,
        sleepWindowStartMinute: start.minute,
        sleepWindowEndHour: end.hour,
        sleepWindowEndMinute: end.minute
      },
      "Janela salva"
    );
  });

  el("downloadCsvBtn").addEventListener("click", () => {
    if (demoMode) {
      downloadDemoCsv();
      showToast("CSV de demonstração gerado (7 dias FIFO).");
      return;
    }
    window.location.href = buildUrl("/api/export.csv");
  });

  el("apiBaseForm").addEventListener("submit", (ev) => {
    ev.preventDefault();
    let raw = el("apiBaseInput").value.trim().replace(/\/+$/, "");
    if (raw && !/^https?:\/\//i.test(raw)) {
      raw = `http://${raw}`;
      el("apiBaseInput").value = raw;
    }
    apiBase = raw;
    consecutiveFailures = 0;
    if (raw) localStorage.setItem("getup_api_base", raw);
    else localStorage.removeItem("getup_api_base");
    showToast(raw ? `Conectando a ${raw}...` : "Usando origem local...");
    refreshAll(true);
  });

  // Inicializacao
  loadPersistedDemoState();
  el("apiBaseInput").value = apiBase;
  updateOvernightTag();
  refreshAll(true);
  pollTimer = setInterval(() => refreshAll(false), POLL_MS);

  window.addEventListener("beforeunload", () => {
    if (pollTimer) clearInterval(pollTimer);
  });
})();
