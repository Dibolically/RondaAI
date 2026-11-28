-- ============================================================================
-- RondaAI — ESP-Mosaico (ESP32-S31) Wearable Enforcement Badge HUD
-- Runtime: Espressif ESP-Claw Lua + LVGL (480x480 Square AMOLED)
-- Hardware Warning: Plug OV3640 / SC101IOT Camera into LEFT H2 (2x10P) slot ONLY!
-- ============================================================================

local SERVER_BASE = "https://establishing-wireless-ownership-tokyo.trycloudflare.com"
local GYRO_BLUR_LIMIT = 0.85 -- rad/s threshold for BMI270 Anti-Blur Gate
local last_haptic_ts = 0

-- Safe hardware wrapper helpers (adapts across ESP-Claw / Mosaico BSP revisions)
local function read_imu_and_compass()
  if sensors and sensors.read_bmi270 and sensors.read_bmm150 then
    local imu = sensors.read_bmi270()
    local mag = sensors.read_bmm150()
    local gyro_rms = math.sqrt((imu.gx ^ 2) + (imu.gy ^ 2) + (imu.gz ^ 2))
    return {
      pitch_deg = imu.pitch or 0,
      roll_deg = imu.roll or 0,
      gyro_rms = gyro_rms,
      compass_deg = mag.heading or 48
    }
  end
  -- Fallback telemetry if invoked in desktop Lua simulator
  return { pitch_deg = 4, roll_deg = 0, gyro_rms = 0.12, compass_deg = 48 }
end

local function pulse_haptic(pattern)
  if haptic and haptic.play then
    if pattern == "DOUBLE_SHAKY_WARN" then
      haptic.play({ 90, 60, 90 })
    elseif pattern == "TRIPLE_ALERT" then
      haptic.play({ 120, 60, 120, 60, 160 })
    elseif pattern ~= "NONE" then
      haptic.play({ 140 })
    end
  end
end

local function capture_jpeg_base64()
  -- Left H2 DVP Camera slot (EEPROM 0x50)
  if camera and camera.capture_jpeg_b64 then
    return camera.capture_jpeg_b64({ quality = 80, width = 640, height = 480 })
  end
  return nil
end

-- Snap button handler on 480x480 capacitive touchscreen
function on_snap_pressed()
  local tel = read_imu_and_compass()

  -- Local edge BMI270 Anti-Blur Gate check before uploading
  if tel.gyro_rms > GYRO_BLUR_LIMIT then
    pulse_haptic("DOUBLE_SHAKY_WARN")
    if ui and ui.set_banner then
      ui.set_banner("HOLD STEADY · BLUR GUARD", "AMBER")
    end
  end

  local img_b64 = capture_jpeg_base64()
  local payload = json.encode({
    image_base64 = img_b64,
    pitch_deg = tel.pitch_deg,
    roll_deg = tel.roll_deg,
    gyro_rms = tel.gyro_rms,
    compass_deg = tel.compass_deg,
    trigger_capture = true
  })

  if http and http.post then
    local resp = http.post(SERVER_BASE .. "/api/device", {
      headers = { ["Content-Type"] = "application/json" },
      body = payload
    })
    if resp and resp.body then
      local data = json.decode(resp.body)
      if data and data.haptic then
        pulse_haptic(data.haptic)
      end
    end
  end
end

-- Poll RondaAI backend every 500ms for Agora RTM / Tool state updates
function poll_badge_hud()
  if not (http and http.get) then return end
  local resp = http.get(SERVER_BASE .. "/api/device")
  if not (resp and resp.status == 200 and resp.body) then return end

  local state = json.decode(resp.body)
  if not state then return end

  if state.haptic_ts and state.haptic_ts ~= last_haptic_ts then
    last_haptic_ts = state.haptic_ts
    pulse_haptic(state.haptic)
  end

  if ui and ui.render_ronda_hud then
    ui.render_ronda_hud({
      hud_state = state.hud_state,
      banner = state.banner,
      subtext = state.subtext,
      licence_ok = state.checklist.licence,
      signboard_ok = state.checklist.signboard,
      hygiene_ok = state.checklist.hygiene
    })
  end
end

print("[RondaAI] ESP-Mosaico 480x480 Badge HUD initialized. Agora WebRTC voice ready.")
