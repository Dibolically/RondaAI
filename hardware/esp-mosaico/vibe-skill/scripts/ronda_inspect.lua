local capability = require("capability")
local json = require("json")

local a = type(args) == "table" and args or {}
local ACTION = tostring(a.action or "capture")
local CATEGORY = string.upper(tostring(a.category or "LICENCE"))
local SUMMARY = tostring(a.summary or "")
local API_BASE = tostring(a.api_base or "https://establishing-wireless-ownership-tokyo.trycloudflare.com")

local result = {
    app = "RondaAI",
    action = ACTION,
    category = CATEGORY,
    photo_saved = nil,
    hud_drawn = false,
    synced = false,
}

-- 1. Capture real JPEG from onboard ESP-Mosaico camera when action == capture
if ACTION == "capture" then
    local ok_cam, cam = pcall(require, "camera")
    local ok_img, img = pcall(require, "image")
    if ok_cam and ok_img then
        local devs = cam.list_devices and cam.list_devices() or {}
        local dev_path = (devs[1] and devs[1].path) or "/dev/video0"
        local ok_open = pcall(cam.open, dev_path)
        if ok_open then
            local ok_f, frame = pcall(cam.get_frame, 3000)
            if ok_f and frame then
                local ok_j, jpg = pcall(img.convert, frame, img.JPEG)
                if ok_j and jpg then
                    local fname = string.format("/nand/photos/ronda_%s_%d.jpg", string.lower(CATEGORY), os.time())
                    pcall(img.save_file, fname, jpg)
                    result.photo_saved = fname
                end
            end
            pcall(cam.close)
        end
    end
end

-- 2. Render RondaAI status HUD on the 480x480 AMOLED display
local ok_disp, display = pcall(require, "display")
if ok_disp and display.open then
    local ok_s, screen = pcall(display.open)
    if ok_s and screen then
        pcall(function()
            screen:begin({ clear = "#061318" })
            if screen.draw_text then
                screen:draw_text(40, 60, "RondaAI | DBKL PBT", { color = "#34d399", size = 28 })
                screen:draw_text(40, 120, "MODE: " .. CATEGORY, { color = "#f8fafc", size = 24 })
                screen:draw_text(40, 180, result.photo_saved and "PHOTO CAPTURED" or "READY TO INSPECT", { color = "#fbbf24", size = 22 })
                if #SUMMARY > 0 then
                    screen:draw_text(40, 240, string.sub(SUMMARY, 1, 36), { color = "#cbd5e1", size = 18 })
                end
            end
            screen:finish()
            result.hud_drawn = true
        end)
    end
end

-- 3. Sync state / finding with RondaAI Command Portal
local ok_http = pcall(function()
    if ACTION == "log_finding" and #SUMMARY > 0 then
        return capability.call("http_request", {
            url = API_BASE .. "/api/tools/log_finding",
            method = "POST",
            headers = { ["Content-Type"] = "application/json", Accept = "application/json" },
            body = json.encode({ category = CATEGORY, officer_summary = SUMMARY }),
            timeout_ms = 10000,
            max_body_bytes = 4096,
        })
    else
        return capability.call("http_request", {
            url = API_BASE .. "/api/device",
            method = "GET",
            headers = { Accept = "application/json" },
            timeout_ms = 10000,
            max_body_bytes = 4096,
        })
    end
end)
if ok_http then
    result.synced = true
end

print(json.encode(result))
