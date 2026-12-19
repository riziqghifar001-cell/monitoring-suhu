const $ = id => document.getElementById(id);

const SUPABASE_URL = "https://rcgcerurtrnfccrwcuns.supabase.co";
const SUPABASE_KEY = "sb_publishable_jatgzAXihteDe_0_0iCDhg_bJXTNVFX";
const TABLE_URL = `${SUPABASE_URL}/rest/v1/sensor_readings`;

const OFFLINE_AFTER_MS = 75000;
const REFRESH_LATEST_MS = 5000;
let requestInProgress = false;

function normalizeRecord(item) {
  if (!item) return null;
  const suhu = Number(item.suhu);
  const kelembapan = Number(item.kelembapan);
  const date = new Date(item.recorded_at);
  if (!Number.isFinite(suhu) || !Number.isFinite(kelembapan) || Number.isNaN(date.getTime())) return null;
  return { suhu, kelembapan, date };
}

async function fetchLatest() {
  const query = new URLSearchParams({
    select: "suhu,kelembapan,recorded_at",
    order: "recorded_at.desc",
    limit: "1"
  });
  const response = await fetch(`${TABLE_URL}?${query.toString()}`, {
    method: "GET",
    headers: { apikey: SUPABASE_KEY, Authorization: `Bearer ${SUPABASE_KEY}` },
    cache: "no-store"
  });
  if (!response.ok) throw new Error(`Supabase HTTP ${response.status}`);
  const rows = await response.json();
  return rows.length ? normalizeRecord(rows[0]) : null;
}

function setStatus(online, text) {
  const dot = $("statusDot");
  const label = $("statusText");
  if (!dot || !label) return;
  dot.className = online ? "status online" : "status offline";
  label.textContent = text;
}

function describeTemperature(suhu) {
  if (suhu < 24) return "Sejuk dan nyaman";
  if (suhu < 27) return "Suhu normal ruangan";
  if (suhu < 30) return "Cukup hangat";
  return "Terasa panas";
}

function showOnline(latest) {
  setStatus(true, "ESP32 Terhubung");
  if ($("temperature")) $("temperature").textContent = latest.suhu.toFixed(1);
  if ($("humidity")) $("humidity").textContent = latest.kelembapan.toFixed(1);
  if ($("temperatureStatus")) $("temperatureStatus").textContent = describeTemperature(latest.suhu);
}

async function refreshLatestData() {
  if (requestInProgress) return;
  requestInProgress = true;
  try {
    const latest = await fetchLatest();
    if (latest && Date.now() - latest.date.getTime() < OFFLINE_AFTER_MS) {
      showOnline(latest);
    } else {
      setStatus(false, "ESP32 Terputus");
    }
  } catch (err) {
    console.error("Gagal mengambil data terbaru:", err);
    setStatus(false, "Kesalahan Koneksi");
  } finally {
    requestInProgress = false;
  }
}

async function initDashboard() {
  setStatus(false, "Memeriksa koneksi...");
  await refreshLatestData();
  setInterval(refreshLatestData, REFRESH_LATEST_MS);
}

if (document.readyState === "loading") {
  document.addEventListener("DOMContentLoaded", initDashboard);
} else {
  initDashboard();
}

