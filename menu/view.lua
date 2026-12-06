-- The menu's screen in the r3i6nos-ansiapps theme: pure Lua (no LÖVE calls), so plain luajit can test it.
-- Row 0 the top bar; rows 1-20 the games list (a list dialog; Settings opens over it); rows 21-23 the command line.

local theme = require("r3i6nos_ansiapps")
local settings = require("settings")
local osk = require("osk")
local battery = require("battery")
local netstatus = require("netstatus")

local view = {}

local TYPE_LABEL = { love115 = "LÖVE 11.5", love120 = "LÖVE 12.0", native = "native", pyxel = "Pyxel", renpy = "Ren'Py", solarus = "Solarus", ags = "AGS", godot = "Godot", dos = "DOS" }

--- Games shown on a page, and the list's place on the screen.
view.LIST = { col = 0, row = theme.DISPLAY_TOP, w = theme.COLS, h = theme.DISPLAY_ROWS }
view.PER_PAGE = theme.listRows(view.LIST.h)

local function typeLabel(e) return TYPE_LABEL[e.type] or e.type end

local FULL = { col = 0, row = theme.DISPLAY_TOP, w = theme.COLS, h = theme.DISPLAY_ROWS }

local function centered(w, h)
  return math.floor((theme.COLS - w) / 2), theme.DISPLAY_TOP + math.floor((theme.DISPLAY_ROWS - h) / 2)
end

local function drawMenu(scr, n)
  local items = {}
  for i, it in ipairs(n.items) do items[i] = { label = it.label, value = it.value } end
  local w, h = n.w or 40, math.min(#items + 2, theme.DISPLAY_ROWS)
  local col, row = centered(w, h)
  theme.listDialog(scr, { col = col, row = row, w = w, h = h, title = n.title, items = items, sel = n.sel, foot = "A Choose  B Back" })
  return n.items[n.sel].hint
end

local function lineStyle(l)
  local st = theme.STYLE
  if l:find("^%[ok%]") then return st.ok end
  if l:find("^%[FAIL%]") then return st.error end
  return st.body
end

local function drawPages(scr, n)
  local pages = #n.pages
  scr:box(FULL.col, FULL.row, FULL.w, FULL.h, {
    title = n.title, right = pages > 1 and ("Page %d/%d"):format(n.page, pages) or nil,
    foot = n.go and ((pages > 1 and "L1/R1 Page  " or "") .. "A Ready  " .. (n.runs and "Y Other run  " or "") .. "B Cancel") or (pages > 1 and "L1/R1 Page  B Back" or "B Back"),
  })
  for i, l in ipairs(n.pages[n.page]) do
    local s = lineStyle(l)
    scr:text(FULL.col + 2, FULL.row + i, theme.fit(l, FULL.w - 4), s.fg, s.bg)
  end
  return n.bad and "It did not work: see the lines above" or nil
end

local function drawOsk(scr, n)
  local o, st = n.osk, theme.STYLE
  scr:box(FULL.col, FULL.row, FULL.w, FULL.h, { title = n.title, foot = "A Type  X Del  Y Layer  Select Hide  Start Done  B Esc" })
  scr:text(2, FULL.row + 2, theme.fit(o.prompt, FULL.w - 4), st.hint.fg, st.hint.bg)
  local shown = o.hidden and string.rep("*", #o.text) or o.text
  local count = ("%d/%d"):format(#o.text, o.max)
  scr:fill(2, FULL.row + 4, FULL.w - 4, 1, 32, st.strong.fg, st.strong.bg)
  local x = scr:text(2, FULL.row + 4, theme.fit(">" .. " " .. shown, FULL.w - 4 - #count - 2), st.strong.fg, st.strong.bg)
  scr:put(x, FULL.row + 4, 219, st.strong.fg, st.strong.bg)
  scr:textRight(FULL.w - 3, FULL.row + 4, count, st.body.fg, st.body.bg)
  if o.error then scr:text(2, FULL.row + 6, theme.fit(o.error, FULL.w - 4), st.error.fg, st.error.bg) end
  local layer = osk.LAYERS[o.layer]
  scr:text(2, FULL.row + 8, "Keys: " .. layer.name, st.body.fg, st.body.bg)
  for r = 1, osk.ROWS do
    for c = 1, osk.COLS do
      local ch = layer.rows[r]:sub(c, c)
      local label = (ch == " ") and "sp" or ch
      local sel = (r == o.row and c == o.col)
      local s = sel and st.select or st.body
      local x0 = 12 + (c - 1) * 4
      scr:text(x0, FULL.row + 9 + (r - 1) * 2, (" %-2s"):format(label), s.fg, s.bg)
    end
  end
  return o.error or "Type with the pad, or a keyboard"
end

-- A wait (rule 18). With n.prog (a report's or the format's progress): what it is doing, a bar of its steps, and the time so far. Without
-- steps the total is truly unknown (a Wi-Fi join, a question to GitHub, a helper that says nothing): a moving indicator, the seconds, and n.why.
local function drawBusy(scr, n)
  local p = n.prog
  local stepped = p and p.step and p.steps
  local w, h = 50, (p or n.why) and 9 or 7
  local col, row = centered(w, h)
  scr:box(col, row, w, h, { title = n.title, foot = n.foot or "B Stop waiting" })
  local st = theme.STYLE
  local bw = w - 6
  scr:text(col + 3, row + 2, n.waiting or "Waiting for the network helper...", st.body.fg, st.body.bg)
  local secs = ("%d s"):format(math.floor(n.elapsed))
  if p then
    local doing = p.doing and p.doing ~= "done" and p.doing or "starting"
    if #doing > bw then doing = doing:sub(1, bw - 1) .. "~" end
    scr:text(col + 3, row + 3, doing, st.hint.fg, st.hint.bg)
  end
  if stepped then
    theme.progressBar(scr, col + 3, row + 5, bw, 100 * p.step / p.steps, st.body)      -- the theme's one bar
    scr:text(col + 3, row + 6, ("step %d of %d   %s"):format(p.step, p.steps, secs), st.hint.fg, st.hint.bg)
  else
    theme.progressMoving(scr, col + 3, row + 5, bw, math.floor(n.elapsed), st.body)
    scr:text(col + 3, row + 6, secs, st.hint.fg, st.hint.bg)
    local why = p and "This one does not say its steps." or n.why
    if why then scr:text(col + 3, row + 7, why, st.hint.fg, st.hint.bg) end
  end
  return "Working: " .. n.title
end

local function drawConfirm(scr, n)
  local items = { { label = n.yes }, { label = "No" } }
  local w, h = 40, 4
  local col, row = centered(w, h)
  theme.listDialog(scr, { col = col, row = row, w = w, h = h, title = n.title, items = items, sel = n.sel, foot = "A Choose  B Back" })
  return n.hint
end

-- PortMaster's notice: page 1 has the terms (first time) or a reminder, then the runtimes' checklist (every PortMaster runtime, two columns, whole pages:
-- L1/R1 turn the page), and the two choices stay at the bottom of every page.
local function drawNotice(scr, n)
  local pm = require("portmaster")
  local st = theme.STYLE
  local w, h = 60, theme.DISPLAY_ROWS
  local col, row = centered(w, h)
  scr:box(col, row, w, h, { title = n.title, right = ("Page %d/%d"):format(n.page, #n.sizes), foot = "A Choose  L1/R1 Page  B Not now" })
  local y = row + 1
  if n.page == 1 then
    for i, line in ipairs(n.first and pm.TERMS or pm.REMINDER) do
      local s = (i == 1) and st.warn or st.body
      scr:text(col + 3, y, theme.fit(line, w - 6), s.fg, s.bg)
      y = y + 1
    end
    y = y + 1
  end
  local installed = 0
  for _, r in ipairs(n.runtimes) do if r.installed then installed = installed + 1 end end
  scr:text(col + 3, y, theme.fit(("Runtimes: %d of %d run here"):format(installed, #n.runtimes), 29), st.strong.fg, st.strong.bg)
  local lx = col + 33
  scr:put(lx, y, 251, st.body.fg, st.body.bg)
  scr:text(lx + 2, y, pm.LEGEND, st.hint.fg, st.hint.bg)
  scr:put(lx, y + 1, 33, st.warn.fg, st.warn.bg)
  scr:text(lx + 2, y + 1, pm.LEGEND2, st.hint.fg, st.hint.bg)
  y = y + 2
  local first = 0
  for p = 1, n.page - 1 do first = first + n.sizes[p] end
  local per = math.ceil(n.sizes[n.page] / pm.COLS)
  local cw = math.floor((w - 6) / pm.COLS)
  for k = 1, n.sizes[n.page] do
    local r = n.runtimes[first + k]
    local c, rr = math.floor((k - 1) / per), (k - 1) % per
    local x = col + 3 + c * cw
    local mark, s = 32, st.hint
    if r.state == "ok" then mark, s = 251, st.body elseif r.state == "downloaded" then mark, s = 33, st.warn end
    scr:put(x, y + rr, mark, s.fg, s.bg)
    scr:text(x + 2, y + rr, theme.fit(r.name, cw - 2), s.fg, s.bg)
  end
  y = row + h - 4
  local go = n.first and "I understand: accept and open" or "Open PortMaster"
  for i, label in ipairs({ go, "Not now" }) do
    local s = (n.sel == i) and st.select or st.strong
    scr:fill(col + 3, y + i - 1, w - 6, 1, 32, s.fg, s.bg)
    scr:text(col + 4, y + i - 1, label, s.fg, s.bg)
  end
  return n.first and "You must accept to go on" or "Unofficial and not supported"
end

-- Date and time: six fields on one row, the chosen one black on cyan.
local function drawClock(scr, n)
  local clock = require("clock")
  local st = theme.STYLE
  local w, h = 52, n.first and 11 or 9
  local col, row = centered(w, h)
  scr:box(col, row, w, h, { title = n.title, foot = n.first and "A Set  B Not now" or "A Set  B Back" })
  local y = row + 2
  if n.first then
    scr:text(col + 3, y, "This unit does not keep the time while it is off,", st.body.fg, st.body.bg)
    scr:text(col + 3, y + 1, "and the reports are stamped with it. Set it once:", st.body.fg, st.body.bg)
    y = y + 3
  end
  local parts, seps = clock.parts(n.c), { "-", "-", "  ", ":", "   ", "" }
  local x = col + 3
  for i, p in ipairs(parts) do
    local s = (i == n.c.field) and st.select or st.strong
    x = scr:text(x, y, p, s.fg, s.bg)
    x = scr:text(x, y, seps[i], st.body.fg, st.body.bg)
  end
  scr:text(col + 3, y + 2, "Left/Right: field  Up/Down: change  L1/R1: faster", st.hint.fg, st.hint.bg)
  local names = { "the year", "the month", "the day", "the hour", "the minute", "the time zone (hours from UTC)" }
  return "Changing " .. names[n.c.field]
end

-- Sound mixer: a row a control (its name, a bar for a level, its value), then the test sound. Whole pages when there are many.
local function drawMixer(scr, n)
  local mixer = require("mixer")
  local st = theme.STYLE
  local page, pages = mixer.page(n)
  scr:box(FULL.col, FULL.row, FULL.w, FULL.h, {
    title = n.title, right = pages > 1 and ("Page %d/%d"):format(page, pages) or nil,
    foot = "Left/Right Change  L1/R1 By 5  B Back",
  })
  local x0, bx, bw, vx = FULL.col + 2, FULL.col + 20, 22, FULL.col + 44
  local function row(y, i, label, frac, value)
    local s = (i == n.sel) and st.select or st.strong
    scr:fill(x0, y, 16, 1, 32, s.fg, s.bg)
    scr:text(x0 + 1, y, theme.fit(label, 14), s.fg, s.bg)
    if frac then
      local filled = math.floor(bw * frac + 0.5)
      for k = 0, bw - 1 do scr:put(bx + k, y, k < filled and 219 or 176, st.body.fg, st.body.bg) end
    end
    scr:text(frac and vx or bx, y, theme.fit(value, FULL.w - 2 - (frac and vx or bx)), st.body.fg, st.body.bg)
  end
  if #n.controls == 0 then
    scr:text(x0, FULL.row + 2, "No mixer controls on the sound card.", st.warn.fg, st.warn.bg)
  end
  local first = (page - 1) * mixer.PER
  for k = 1, mixer.PER do
    local c = n.controls[first + k]
    if not c then break end
    local value = mixer.valueText(c)
    if #c.items > 0 then value = "< " .. value .. " >" end
    row(FULL.row + 1 + k, first + k, c.name, mixer.fraction(c), value)
  end
  row(FULL.row + FULL.h - 3, mixer.rows(n), "Test sound", nil, "< " .. mixer.SOUNDS[n.sound] .. " >")
  return mixer.hint(n)
end

-- The Keymap test (docs/r3i6nos-mapping.md): the buttons held, the sticks and the last presses; it acts on nothing.
local function drawKeytest(scr, n)
  local keymap = require("r3i6nos_keymap")
  local st = theme.STYLE
  scr:box(FULL.col, FULL.row, FULL.w, FULL.h, { title = n.title, foot = "B or L1+R1 Back" })
  local t = { log = n.t.log, reader = n.reader or n.t.reader }
  for i, l in ipairs(keymap.test_lines(t)) do
    if FULL.row + i >= FULL.row + FULL.h - 1 then break end
    local s = (i <= 2) and st.hint or st.body
    scr:text(FULL.col + 2, FULL.row + i, theme.fit(l, FULL.w - 4), s.fg, s.bg)
  end
  return "Nothing here does anything"
end

--- Draw the Settings dialog's top screen. Returns the reply (a hint) and the breadcrumb for the command line.
function view.dialog(scr, d)
  local n = settings.node(d)
  local hint
  if n.kind == "menu" then hint = drawMenu(scr, n)
  elseif n.kind == "pages" then hint = drawPages(scr, n)
  elseif n.kind == "osk" then hint = drawOsk(scr, n)
  elseif n.kind == "busy" then hint = drawBusy(scr, n)
  elseif n.kind == "confirm" then hint = drawConfirm(scr, n)
  elseif n.kind == "notice" then hint = drawNotice(scr, n)
  elseif n.kind == "clock" then hint = drawClock(scr, n)
  elseif n.kind == "mixer" then hint = drawMixer(scr, n)
  elseif n.kind == "keytest" then hint = drawKeytest(scr, n) end
  local titles = {}
  for i, node in ipairs(d.stack) do titles[i] = node.title end
  return hint, table.concat(titles, " > "):lower()
end

--- The battery at the top right (state.battery is a reading from battery.read(), nil when there is none). Low and discharging: white on red.
--- The cells of the top bar's battery as glyphs: the charge glyph (a bolt) when charging, the battery in quarters, then the percent. nil with no battery.
local function batteryCells(reading)
  local g, kind = battery.glyphs(reading)
  if not g then return nil end
  local cells = {}
  for _, name in ipairs(g.names) do for _, c in ipairs(theme.glyph(name)) do cells[#cells + 1] = c end end
  cells[#cells + 1] = 32
  for _, c in ipairs(theme.decode(g.text)) do cells[#cells + 1] = c end
  return cells, kind
end

function view.battery(scr, reading)
  local cells, gkind
  if theme.monoEnabled() then cells, gkind = batteryCells(reading) end
  local text, kind = battery.indicator(reading)
  if cells then text, kind = cells, gkind end
  if not text then return end
  local fg, bg = theme.STYLE.bar.fg, theme.STYLE.bar.bg
  if kind == "low" then fg, bg = theme.WHITE, theme.RED
  elseif kind == "charging" then fg = theme.LIGHT_GREEN end
  scr:textRight(theme.COLS - 2, theme.TOP_ROW, text, fg, bg)
end

--- The network at the top, left of the battery: "ë" wired, "¥" and three cells of signal for Wi-Fi (state.net from netstatus.read(), nil or no link: nothing).
function view.net(scr, net, reading)
  local text = netstatus.indicator(net)
  if not text then return end
  local bat = battery.indicator(reading)
  if theme.monoEnabled() then
    local g = netstatus.glyphs(net)
    local cells = {}
    if g.wired then cells[#cells + 1] = 137 end
    for _, name in ipairs(g.names) do
      if #cells > 0 then cells[#cells + 1] = 32 end
      for _, c in ipairs(theme.glyph(name)) do cells[#cells + 1] = c end
    end
    text = cells
    bat = batteryCells(reading)
  end
  local right = theme.COLS - 2
  if bat then right = right - theme.width(bat) - 1 end
  scr:textRight(right, theme.TOP_ROW, text, theme.STYLE.bar.fg, theme.STYLE.bar.bg)
end

--- The start-up screen, drawn at once, before the card is scanned, so the panel is never black while the menu loads.
--- done of total steps, and what the step is doing.
function view.splash(scr, done, total, doing, build)
  scr:clear()
  local st = theme.STYLE
  theme.topBar(scr, "r3i6nos")
  local w, h = 40, 9
  local col, row = centered(w, h)
  scr:box(col, row, w, h, { title = "r3i6nos", foot = "Starting" })
  scr:text(col + 3, row + 2, theme.fit(doing, w - 6), st.hint.fg, st.hint.bg)
  local bw = w - 6
  local filled = total > 0 and math.floor(bw * done / total + 0.5) or 0
  for i = 0, bw - 1 do scr:put(col + 3 + i, row + 4, i < filled and 219 or 176, st.body.fg, st.body.bg) end
  scr:text(col + 3, row + 6, theme.fit(view.buildLine(build), w - 6), st.hint.fg, st.hint.bg) -- rule 12: the version, the commit and the date
end

--- The splash's version line from /etc/r3i6nos-release's keys (VERSION, COMMIT, COMMIT_DATE; nil: unknown): "v0.1.0 1a2b3c4d5e 2026-11-24".
function view.buildLine(b)
  b = b or {}
  local commit = b.COMMIT or "unknown"
  if commit:match("^%x+$") and #commit >= 10 then commit = commit:sub(1, 10) end
  return ("v%s %s %s%s"):format(b.VERSION or "unknown", commit, b.COMMIT_DATE or b.BUILT or "unknown", b.MODIFIED == "1" and " +changes" or "")
end

--- Draw the whole screen. state: entries, selected (1-based), dialog (settings state), reply (optional { text, kind }).
function view.render(scr, state)
  scr:clear()
  local entries, sel = state.entries, state.selected
  local n = #entries
  theme.topBar(scr, ("r3i6nos  %d %s"):format(n, n == 1 and "app" or "apps"))
  view.battery(scr, state.battery)
  view.net(scr, state.net, state.battery)

  local items = {}
  for i, e in ipairs(entries) do items[i] = { label = e.title, value = typeLabel(e) } end
  theme.listDialog(scr, {
    col = view.LIST.col, row = view.LIST.row, w = view.LIST.w, h = view.LIST.h,
    title = "Games and apps", items = items, sel = sel,
    foot = "A Run  R1+Up/Down Page  Y Menu",
    empty = { "Nothing here yet.", "", "Drop a .love into Love 11.5 or Love 12.0,", "or an ARM64 .deb into native_deb, and reboot." },
  })

  local reply, kind = state.reply and state.reply.text, state.reply and state.reply.kind
  local line, left, right
  local e = entries[sel]
  if e then
    reply = reply or e.target
    line, left, right = "run " .. e.title, ("%d of %d"):format(sel, n), typeLabel(e)
  else
    left = "0 of 0"
  end

  local ins = state.install -- rule 18: a package is being installed (over SSH): what, how far, as the command line's reply
  if ins then
    reply, kind = ("%s  %s  %d of %d"):format(ins.doing, theme.progressText(ins.step * 100 / ins.steps), ins.step, ins.steps), nil
  end

  local d = state.dialog
  if d and settings.isOpen(d) then
    local hint, crumb = view.dialog(scr, d)
    reply, kind = hint, nil
    line, left, right = crumb, nil, nil
  end

  theme.commandLine(scr, { reply = reply, kind = kind, line = line, caret = true, left = left, right = right })
end

return view
