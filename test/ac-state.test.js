const test = require("node:test");
const assert = require("node:assert/strict");
const acStateHandler = require("../api/ac-state");

test("AC state endpoint returns state without an access token", async () => {
  const previousUrl = process.env.SUPABASE_URL;
  const previousKey = process.env.SUPABASE_SERVICE_ROLE_KEY;
  const previousFetch = global.fetch;
  process.env.SUPABASE_URL = "https://example.supabase.co";
  process.env.SUPABASE_SERVICE_ROLE_KEY = "server-key";
  global.fetch = async (url, options) => {
    assert.equal(
      url,
      "https://example.supabase.co/rest/v1/ac_state?device_id=eq.esp32-kamar&select=device_id,rev,power,temp,ac_temp_command,ac_mode,fan,swing,quiet,turbo,sleep,mode,est_kwh_bulan_ini,est_biaya_bulan_ini,budget_rp_bulan,sisa_kwh_bulanan,sisa_kwh_harian,limit_siang,limit_malam,updated_by,updated_at&limit=1"
    );
    assert.equal(options.headers.Authorization, "Bearer server-key");
    return {
      ok: true,
      json: async () => [{ power: false, updated_at: new Date().toISOString() }]
    };
  };

  const response = {
    code: 200,
    headers: {},
    setHeader(name, value) {
      this.headers[name] = value;
    },
    status(code) {
      this.code = code;
      return this;
    },
    json(body) {
      this.body = body;
      return this;
    }
  };

  try {
    await acStateHandler({ method: "GET", headers: {} }, response);
    assert.equal(response.code, 200);
    assert.equal(response.body.state.power, false);
  } finally {
    if (previousUrl === undefined) delete process.env.SUPABASE_URL;
    else process.env.SUPABASE_URL = previousUrl;
    if (previousKey === undefined) delete process.env.SUPABASE_SERVICE_ROLE_KEY;
    else process.env.SUPABASE_SERVICE_ROLE_KEY = previousKey;
    global.fetch = previousFetch;
  }
});
