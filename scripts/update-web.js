const fs = require("fs");
const path = require("path");

const file = path.join(__dirname, "..", "public", "ac-weather-control.js");
let code = fs.readFileSync(file, "utf8");

if (!code.includes("ac-sisa-harian")) {
  code = code.replace(
    "<div>\n            <span class=\"muted-label\" style=\"font-size:11px\">Estimasi Energi Bulan Ini</span>\n            <div style=\"font-size:18px;font-weight:700\"><span id=\"ac-est-kwh\">0.00</span> kWh</div>\n          </div>",
    "<div>\n            <span class=\"muted-label\" style=\"font-size:11px\">Estimasi Energi Bulan Ini</span>\n            <div style=\"font-size:18px;font-weight:700\"><span id=\"ac-est-kwh\">0.00</span> kWh</div>\n            <div style=\"font-size:11px;color:#555;margin-top:2px\">Sisa Bulan: <strong id=\"ac-sisa-bulan\">0.00</strong> kWh</div>\n          </div>"
  );
  code = code.replace(
    "<div>\n            <span class=\"muted-label\" style=\"font-size:11px\">Estimasi Biaya / Anggaran</span>\n            <div style=\"font-size:16px;font-weight:700;color:#1b5e20\">Rp <span id=\"ac-est-biaya\">0</span> / Rp 100k</div>\n          </div>",
    "<div>\n            <span class=\"muted-label\" style=\"font-size:11px\">Estimasi Biaya / Anggaran</span>\n            <div style=\"font-size:16px;font-weight:700;color:#1b5e20\">Rp <span id=\"ac-est-biaya\">0</span> / Rp 50k</div>\n            <div style=\"font-size:11px;color:#1b5e20;margin-top:2px\">Sisa Hari Ini: <strong id=\"ac-sisa-harian\">0.00</strong> kWh</div>\n          </div>"
  );
  code = code.replace(
    "if (a.est_biaya_bulan_ini !== undefined) state.estBiaya = Number(a.est_biaya_bulan_ini) || 0;",
    "if (a.est_biaya_bulan_ini !== undefined) state.estBiaya = Number(a.est_biaya_bulan_ini) || 0;\n        if (a.sisa_kwh_bulanan !== undefined) state.sisaBulan = Number(a.sisa_kwh_bulanan) || 0;\n        if (a.sisa_kwh_harian !== undefined) state.sisaHarian = Number(a.sisa_kwh_harian) || 0;"
  );
  code = code.replace(
    "if ($(\"ac-est-biaya\")) $(\"ac-est-biaya\").textContent = Math.round(state.estBiaya).toLocaleString(\"id-ID\");",
    "if ($(\"ac-est-biaya\")) $(\"ac-est-biaya\").textContent = Math.round(state.estBiaya).toLocaleString(\"id-ID\");\n      if ($(\"ac-sisa-bulan\")) $(\"ac-sisa-bulan\").textContent = (state.sisaBulan || 0).toFixed(2);\n      if ($(\"ac-sisa-harian\")) $(\"ac-sisa-harian\").textContent = (state.sisaHarian || 0).toFixed(2);"
  );
  fs.writeFileSync(file, code, "utf8");
  console.log("SUKSES: File berhasil diperbarui!");
} else {
  console.log("INFO: Elemen sudah ada.");
}
