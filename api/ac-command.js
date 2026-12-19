module.exports = async function handler(req, res) {
  res.setHeader("Cache-Control", "no-store");

  if (req.method !== "POST") {
    res.setHeader("Allow", "POST");
    return res.status(405).json({ error: "Method not allowed" });
  }

  const supabaseUrl = process.env.SUPABASE_URL;
  const serviceKey = process.env.SUPABASE_SERVICE_ROLE_KEY;

  if (!supabaseUrl || !serviceKey) {
    return res.status(500).json({ error: "Konfigurasi server belum lengkap" });
  }

  try {
    const b = req.body || {};
    if (typeof b !== "object" || Array.isArray(b)) {
      return res.status(400).json({ error: "Format request tidak valid" });
    }

    if (
      (b.reset_kwh !== undefined && typeof b.reset_kwh !== "boolean") ||
      (b.update_settings_only !== undefined &&
        typeof b.update_settings_only !== "boolean") ||
      (b.sync_power !== undefined && typeof b.sync_power !== "boolean")
    ) {
      return res.status(400).json({ error: "Flag perintah tidak valid" });
    }

    const command = {
      mode: b.mode,
      power: b.power,
      temp: b.temp !== undefined ? Number(b.temp) : undefined,
      ac_mode: b.ac_mode,
      fan: b.fan,
      swing: b.swing,
      quiet: b.quiet,
      turbo: b.turbo,
      sleep: b.sleep,
      sync_power: b.sync_power === true,
      limit_siang: b.limit_siang !== undefined ? Number(b.limit_siang) : undefined,
      limit_malam: b.limit_malam !== undefined ? Number(b.limit_malam) : undefined,
      budget_rp_bulan: b.budget_rp_bulan !== undefined ? Number(b.budget_rp_bulan) : undefined,
      reset_kwh: b.reset_kwh === true,
      update_settings_only: b.update_settings_only === true
    };

    if (command.reset_kwh) {
      if (Object.keys(b).some(key => key !== "reset_kwh")) {
        return res.status(400).json({ error: "Request reset kWh tidak valid" });
      }
    } else if (command.update_settings_only) {
      if (
        Object.keys(b).some(key =>
          !["update_settings_only", "limit_siang", "limit_malam", "budget_rp_bulan"].includes(key)
        ) ||
        command.limit_siang === undefined ||
        command.limit_malam === undefined ||
        command.budget_rp_bulan === undefined
      ) {
        return res.status(400).json({ error: "Pengaturan sistem belum lengkap" });
      }
    } else {
      if (!["manual", "auto"].includes(command.mode))
        return res.status(400).json({ error: "Mode kontrol tidak valid" });

      if (typeof command.power !== "boolean")
        return res.status(400).json({ error: "Power tidak valid" });

      if (!Number.isInteger(command.temp) || command.temp < 16 || command.temp > 30)
        return res.status(400).json({ error: "Suhu harus 16-30°C" });

      if (!["cool", "dry", "fan", "heat"].includes(command.ac_mode))
        return res.status(400).json({ error: "Mode AC tidak valid" });

      if (!["auto", "low", "med", "medium", "high"].includes(command.fan))
        return res.status(400).json({ error: "Kipas tidak valid" });

      for (const key of ["swing", "quiet", "turbo", "sleep", "sync_power"]) {
        if (typeof command[key] !== "boolean")
          return res.status(400).json({ error: "Pengaturan " + key + " tidak valid" });
      }
    }

    if (command.limit_siang !== undefined && (isNaN(command.limit_siang) || command.limit_siang < 16 || command.limit_siang > 35))
      return res.status(400).json({ error: "Limit siang tidak valid (16-35°C)" });

    if (command.limit_malam !== undefined && (isNaN(command.limit_malam) || command.limit_malam < 16 || command.limit_malam > 35))
      return res.status(400).json({ error: "Limit malam tidak valid (16-35°C)" });

    if (command.budget_rp_bulan !== undefined &&
        (!Number.isFinite(command.budget_rp_bulan) || command.budget_rp_bulan < 10000))
      return res.status(400).json({ error: "Anggaran bulanan minimal Rp10.000" });

    if (command.reset_kwh || command.update_settings_only) {
      const stateResponse = await fetch(
        supabaseUrl.replace(/\/+$/, "") +
          "/rest/v1/ac_state?device_id=eq.esp32-kamar&select=rev,sisa_kwh_bulanan&limit=1",
        {
          headers: {
            "apikey": serviceKey,
            "Authorization": "Bearer " + serviceKey
          }
        }
      );
      const states = await stateResponse.json().catch(() => null);

      if (!stateResponse.ok) {
        console.error("Supabase AC state read error:", stateResponse.status, states);
        return res.status(502).json({ error: "Gagal membaca status AC saat memproses pengaturan" });
      }

      if (!Array.isArray(states) || !states[0] || !Number.isInteger(states[0].rev)) {
        return res.status(409).json({ error: "Status AC belum tersedia atau tidak valid" });
      }

      const current = states[0];
      const update = {
        rev: current.rev + 1,
        updated_by: "dashboard",
        updated_at: new Date().toISOString()
      };

      if (command.reset_kwh) {
        update.est_kwh_bulan_ini = 0;
        update.est_biaya_bulan_ini = 0;
        update.sisa_kwh_harian = current.sisa_kwh_bulanan;
        update.reset_kwh = true;
      } else {
        update.limit_siang = command.limit_siang;
        update.limit_malam = command.limit_malam;
        update.budget_rp_bulan = command.budget_rp_bulan;
      }

      const updateResponse = await fetch(
        supabaseUrl.replace(/\/+$/, "") +
          `/rest/v1/ac_state?device_id=eq.esp32-kamar&rev=eq.${current.rev}`,
        {
          method: "PATCH",
          headers: {
            "Content-Type": "application/json",
            "Prefer": "return=representation",
            "apikey": serviceKey,
            "Authorization": "Bearer " + serviceKey
          },
          body: JSON.stringify(update)
        }
      );
      const updatedStates = await updateResponse.json().catch(() => null);

      if (!updateResponse.ok) {
        console.error("Supabase AC state update error:", updateResponse.status, updatedStates);
        return res.status(502).json({ error: "Gagal menyimpan pengaturan ke Supabase" });
      }

      if (!Array.isArray(updatedStates) || !updatedStates[0]) {
        return res.status(409).json({ error: "Status AC berubah. Muat ulang lalu coba lagi." });
      }

      return res.status(200).json({ success: true, state: updatedStates[0] });
    }

    const response = await fetch(
      supabaseUrl.replace(/\/+$/, "") + "/rest/v1/rpc/set_ac_command",
      {
        method: "POST",
        headers: {
          "Content-Type": "application/json",
          "apikey": serviceKey,
          "Authorization": "Bearer " + serviceKey
        },
        body: JSON.stringify({ p_command: command })
      }
    );

    const result = await response.json().catch(() => null);

    if (!response.ok) {
      console.error("Supabase RPC error:", response.status, result);
      return res.status(502).json({ error: (result && (result.message || result.details || result.hint)) || "Gagal menyimpan pengaturan ke Supabase", code: result && result.code });
    }

    return res.status(200).json(result);
  } catch (error) {
    console.error(error);
    return res.status(500).json({ error: "Kesalahan server" });
  }
};
