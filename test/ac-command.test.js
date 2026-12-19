const test = require("node:test");
const assert = require("node:assert/strict");
const acCommandHandler = require("../api/ac-command");

function createResponse() {
  return {
    code: 200,
    body: null,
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
}

test("AC command endpoint rejects a string reset flag before calling Supabase", async () => {
  const previousUrl = process.env.SUPABASE_URL;
  const previousKey = process.env.SUPABASE_SERVICE_ROLE_KEY;
  const previousFetch = global.fetch;
  let fetchCalled = false;
  process.env.SUPABASE_URL = "https://example.supabase.co";
  process.env.SUPABASE_SERVICE_ROLE_KEY = "server-key";
  global.fetch = async () => {
    fetchCalled = true;
    throw new Error("Fetch must not be called for invalid input");
  };

  try {
    const response = createResponse();
    await acCommandHandler({
      method: "POST",
      body: { reset_kwh: "false" }
    }, response);

    assert.equal(response.code, 400);
    assert.equal(fetchCalled, false);
  } finally {
    if (previousUrl === undefined) delete process.env.SUPABASE_URL;
    else process.env.SUPABASE_URL = previousUrl;
    if (previousKey === undefined) delete process.env.SUPABASE_SERVICE_ROLE_KEY;
    else process.env.SUPABASE_SERVICE_ROLE_KEY = previousKey;
    global.fetch = previousFetch;
  }
});

test("settings-only command rejects AC controls before calling Supabase", async () => {
  const previousUrl = process.env.SUPABASE_URL;
  const previousKey = process.env.SUPABASE_SERVICE_ROLE_KEY;
  const previousFetch = global.fetch;
  let fetchCalled = false;
  process.env.SUPABASE_URL = "https://example.supabase.co";
  process.env.SUPABASE_SERVICE_ROLE_KEY = "server-key";
  global.fetch = async () => {
    fetchCalled = true;
    throw new Error("Fetch must not be called for invalid input");
  };

  try {
    const response = createResponse();
    await acCommandHandler({
      method: "POST",
      body: {
        update_settings_only: true,
        limit_siang: 29,
        limit_malam: 28,
        budget_rp_bulan: 100000,
        power: false
      }
    }, response);

    assert.equal(response.code, 400);
    assert.equal(fetchCalled, false);
  } finally {
    if (previousUrl === undefined) delete process.env.SUPABASE_URL;
    else process.env.SUPABASE_URL = previousUrl;
    if (previousKey === undefined) delete process.env.SUPABASE_SERVICE_ROLE_KEY;
    else process.env.SUPABASE_SERVICE_ROLE_KEY = previousKey;
    global.fetch = previousFetch;
  }
});

test("settings-only command updates settings without invoking the AC command RPC", async () => {
  const previousUrl = process.env.SUPABASE_URL;
  const previousKey = process.env.SUPABASE_SERVICE_ROLE_KEY;
  const previousFetch = global.fetch;
  let updatePayload;
  process.env.SUPABASE_URL = "https://example.supabase.co";
  process.env.SUPABASE_SERVICE_ROLE_KEY = "server-key";
  global.fetch = async (url, options) => {
    if (options.method === "PATCH") {
      assert.equal(url, "https://example.supabase.co/rest/v1/ac_state?device_id=eq.esp32-kamar&rev=eq.4");
      updatePayload = JSON.parse(options.body);
      return {
        ok: true,
        status: 200,
        json: async () => [{ ...updatePayload, temp: 25 }]
      };
    }

    assert.equal(url, "https://example.supabase.co/rest/v1/ac_state?device_id=eq.esp32-kamar&select=rev,sisa_kwh_bulanan&limit=1");
    return { ok: true, status: 200, json: async () => [{ rev: 4, sisa_kwh_bulanan: 8 }] };
  };

  try {
    const response = createResponse();
    await acCommandHandler({
      method: "POST",
      body: {
        update_settings_only: true,
        limit_siang: 30,
        limit_malam: 27,
        budget_rp_bulan: 150000
      }
    }, response);

    assert.equal(response.code, 200);
    assert.equal(updatePayload.limit_siang, 30);
    assert.equal(updatePayload.limit_malam, 27);
    assert.equal(updatePayload.budget_rp_bulan, 150000);
    assert.equal(updatePayload.rev, 5);
    assert.equal(Object.prototype.hasOwnProperty.call(updatePayload, "temp"), false);
    assert.equal(response.body.state.temp, 25);
  } finally {
    if (previousUrl === undefined) delete process.env.SUPABASE_URL;
    else process.env.SUPABASE_URL = previousUrl;
    if (previousKey === undefined) delete process.env.SUPABASE_SERVICE_ROLE_KEY;
    else process.env.SUPABASE_SERVICE_ROLE_KEY = previousKey;
    global.fetch = previousFetch;
  }
});

test("kWh reset clears cloud stats and queues the reset for the ESP", async () => {
  const previousUrl = process.env.SUPABASE_URL;
  const previousKey = process.env.SUPABASE_SERVICE_ROLE_KEY;
  const previousFetch = global.fetch;
  let updatePayload;
  process.env.SUPABASE_URL = "https://example.supabase.co";
  process.env.SUPABASE_SERVICE_ROLE_KEY = "server-key";
  global.fetch = async (url, options) => {
    if (options.method === "PATCH") {
      assert.equal(url, "https://example.supabase.co/rest/v1/ac_state?device_id=eq.esp32-kamar&rev=eq.7");
      updatePayload = JSON.parse(options.body);
      return {
        ok: true,
        status: 200,
        json: async () => [{ ...updatePayload, temp: 24 }]
      };
    }

    assert.equal(url, "https://example.supabase.co/rest/v1/ac_state?device_id=eq.esp32-kamar&select=rev,sisa_kwh_bulanan&limit=1");
    return { ok: true, status: 200, json: async () => [{ rev: 7, sisa_kwh_bulanan: 6 }] };
  };

  try {
    const response = createResponse();
    await acCommandHandler({
      method: "POST",
      body: { reset_kwh: true }
    }, response);

    assert.equal(response.code, 200);
    assert.equal(updatePayload.est_kwh_bulan_ini, 0);
    assert.equal(updatePayload.est_biaya_bulan_ini, 0);
    assert.equal(updatePayload.sisa_kwh_harian, 6);
    assert.equal(updatePayload.reset_kwh, true);
    assert.equal(updatePayload.rev, 8);
    assert.equal(Object.prototype.hasOwnProperty.call(updatePayload, "temp"), false);
  } finally {
    if (previousUrl === undefined) delete process.env.SUPABASE_URL;
    else process.env.SUPABASE_URL = previousUrl;
    if (previousKey === undefined) delete process.env.SUPABASE_SERVICE_ROLE_KEY;
    else process.env.SUPABASE_SERVICE_ROLE_KEY = previousKey;
    global.fetch = previousFetch;
  }
});

test("settings update reports a conflict when the AC state revision changes", async () => {
  const previousUrl = process.env.SUPABASE_URL;
  const previousKey = process.env.SUPABASE_SERVICE_ROLE_KEY;
  const previousFetch = global.fetch;
  process.env.SUPABASE_URL = "https://example.supabase.co";
  process.env.SUPABASE_SERVICE_ROLE_KEY = "server-key";
  global.fetch = async (url, options) => {
    if (options.method === "PATCH") {
      return { ok: true, status: 200, json: async () => [] };
    }

    return { ok: true, status: 200, json: async () => [{ rev: 2, sisa_kwh_bulanan: 5 }] };
  };

  try {
    const response = createResponse();
    await acCommandHandler({
      method: "POST",
      body: {
        update_settings_only: true,
        limit_siang: 30,
        limit_malam: 27,
        budget_rp_bulan: 150000
      }
    }, response);

    assert.equal(response.code, 409);
    assert.match(response.body.error, /berubah/);
  } finally {
    if (previousUrl === undefined) delete process.env.SUPABASE_URL;
    else process.env.SUPABASE_URL = previousUrl;
    if (previousKey === undefined) delete process.env.SUPABASE_SERVICE_ROLE_KEY;
    else process.env.SUPABASE_SERVICE_ROLE_KEY = previousKey;
    global.fetch = previousFetch;
  }
});
