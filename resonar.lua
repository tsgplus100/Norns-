-- RESONAR 1.0
-- resonadores que se afinan
-- solos con la entrada, y un
-- difuminado para los agudos
--
-- la entrada estéreo se parte
-- en dos bandas:
-- graves y medios -> seis
--   resonadores afinados a la
--   nota que suena (se detecta
--   sola y se desliza lento)
-- agudos (pájaros, grillos) ->
--   difuminado espectral
-- y al final, reverb larga.
--
-- E1 cambia de página
-- E2 / E3 los parámetros
-- K2 la acción de la página
-- K3 fija la nota detectada
--   (en cualquier página)
--
-- páginas:
-- BANDAS     cruce / agudos
-- NOTA       estabilidad /
--            deslizamiento
--            (K2 cuantizar)
-- ARMONÍA    registro /
--            intervalo o acorde
--            (K2 cambia de modo)
-- RESONADOR  duración / mezcla
--            (K2 on/off)
-- TIMBRE     brillo / cuerpo
--            (K2 campana/cuerda)
-- DIFUMINADO cantidad / mezcla
--            (K2 congelar)
-- REVERB     duración / mezcla
--            (K2 on/off)
-- LFO 1-3    destino / profund.
--            K2: velocidad / forma
-- SALIDA     entrada / salida
--
-- los LFO van a cualquier
-- parámetro, incluso a otro
-- LFO o al acorde.
--
-- MIDI CC desde el 20, en el
-- orden de PARAMETERS > MIDI.
--
-- baja MONITOR en el mixer si
-- no quieres la entrada seca.
-- lo que suena en TAPE no
-- entra a RESONAR.
--
-- necesita lib/Engine_Resonar.sc:
-- tras instalar, SYSTEM > RESTART.

engine.name = "Resonar"

local VERSION = "1.0"

-- ===========================================================================
-- armonía
-- ===========================================================================
local INTERVALOS = {
  { -12, "8va abajo" }, { -7, "5ta abajo" }, { -5, "4ta abajo" },
  { 1, "2da m" }, { 2, "2da M" }, { 3, "3ra m" }, { 4, "3ra M" }, { 5, "4ta" },
  { 6, "tritono" }, { 7, "5ta" }, { 8, "6ta m" }, { 9, "6ta M" },
  { 10, "7ma m" }, { 11, "7ma M" }, { 12, "8va" }, { 19, "8va + 5ta" }, { 24, "2 8vas" },
}
local ACORDES = {
  { "5ta y 8va", { 0, 7, 12 } },
  { "4ta y 8va", { 0, 5, 12 } },
  { "menor", { 0, 3, 7 } },
  { "mayor", { 0, 4, 7 } },
  { "7ma menor", { 0, 3, 7, 10 } },
  { "serie armónica", { 0, 12, 19.02, 24, 27.86, 31.02 } },
  { "cluster", { 0, 2, 3, 5 } },
}
local NOTAS = { "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" }

local function nombre_nota(m)
  local n = math.floor(m + 0.5)
  local cents = math.floor((m - n) * 100 + 0.5)
  local txt = NOTAS[n % 12 + 1] .. (n // 12 - 1)
  if math.abs(cents) >= 5 then txt = txt .. string.format(" %+d", cents) end
  return txt
end

-- ===========================================================================
-- estado
-- ===========================================================================
local pagina = 1
local nota, seguro = 57, 0
local in_l, in_r = 0, 0
local vista_lfo = { 1, 1, 1 } -- 1: destino/profundidad, 2: velocidad/forma
local voces = { semis = { 0, 7 }, amps = { 1, 0.9 } }

-- ===========================================================================
-- modulación: todo parámetro modulable tiene una función que aplica su
-- valor efectivo (el del parámetro más lo que sumen los LFO)
-- ===========================================================================
local LFOS = 3
local FORMAS = { "seno", "triángulo", "deriva", "azar" }
local lfo = {}
for i = 1, LFOS do
  lfo[i] = { fase = math.random(), valor = 0, azar = 0, previo = 0, prof = 0, vel = 0.05 }
end

local MODULABLES = {}   -- ids en orden
local LARGO = {}        -- id -> nombre con su grupo, para elegir destino
local APLICAR = {}      -- id -> función(valor efectivo)
local grupo_actual = ""

local function destino(i)
  local d = params:get("lfo" .. i .. "_destino")
  return d > 1 and MODULABLES[d - 1] or nil
end

-- valor efectivo: el del parámetro movido por los LFO que lo apuntan
local function valor(id)
  local p = params:lookup_param(id)
  local v = p:get()
  local mod = 0
  for i = 1, LFOS do
    if destino(i) == id then mod = mod + lfo[i].valor * lfo[i].prof end
  end
  if mod == 0 then return v end
  if p.controlspec then
    local s = p.controlspec
    return s:map(util.clamp(s:unmap(v) + mod * 0.5, 0, 1))
  elseif p.options then
    local n = #p.options
    return util.clamp(math.floor(v + mod * 0.5 * (n - 1) + 0.5), 1, n)
  end
  return v
end

local function aplicar(id)
  local f = APLICAR[id]
  if f then f(valor(id)) end
end

local function registrar(id, f)
  table.insert(MODULABLES, id)
  LARGO[id] = (grupo_actual ~= "" and (grupo_actual .. " ") or "") .. params:lookup_param(id).name
  APLICAR[id] = f
  params:set_action(id, function() aplicar(id) end)
end

local function avanzar_lfos(dt)
  for i = 1, LFOS do
    local l = lfo[i]
    local fase = l.fase + l.vel * dt
    if fase >= 1 then l.previo, l.azar = l.azar, math.random() * 2 - 1 end
    l.fase = fase % 1
    local forma = valor("lfo" .. i .. "_forma")
    if forma == 1 then
      l.valor = math.sin(l.fase * 2 * math.pi)
    elseif forma == 2 then
      l.valor = 1 - 4 * math.abs(l.fase - 0.5)
    elseif forma == 3 then
      local t = (1 - math.cos(l.fase * math.pi)) / 2
      l.valor = l.previo + (l.azar - l.previo) * t
    else
      l.valor = l.azar
    end
  end
end

-- ===========================================================================
-- parámetros
-- ===========================================================================
local function cs(min, max, warp, step, default, unidad, quantum)
  return controlspec.new(min, max, warp, step or 0, default, unidad or "", quantum)
end

local function pct(p) return string.format("%d%%", math.floor(p:get() * 100 + 0.5)) end
local function seg(p)
  local v = p:get()
  return v < 1 and string.format("%d ms", math.floor(v * 1000 + 0.5)) or string.format("%.1f s", v)
end
local function hz(p)
  local v = p:get()
  return v >= 1000 and string.format("%.1f kHz", v / 1000) or string.format("%d Hz", math.floor(v + 0.5))
end
local function lento(p)
  local v = p:get()
  return v < 0.1 and string.format("%.0f s", 1 / v) or string.format("%.2f Hz", v)
end

-- un control que va directo a un comando del motor
local function control(id, nombre, spec, formato, cmd)
  params:add_control(id, nombre, spec, formato)
  registrar(id, function(v) engine[cmd](v) end)
end

-- una opción que va al motor como 0, 1, 2...
local function opcion(id, nombre, opciones, def, cmd)
  params:add_option(id, nombre, opciones, def)
  registrar(id, function(v) engine[cmd](v - 1) end)
end

local function grupo(id, nombre, n, corto)
  params:add_group(id, nombre, n)
  grupo_actual = corto or ""
end

local function actualizar_voces()
  local semis, amps = {}, {}
  if valor("modo") == 1 then
    semis = { 0, INTERVALOS[valor("intervalo")][1] }
    amps = { 1, 0.9 }
  else
    local a = ACORDES[valor("acorde")][2]
    for k, s in ipairs(a) do
      semis[k] = s
      amps[k] = k == 1 and 1 or 0.85 / math.sqrt(k - 1)
    end
  end
  voces.semis, voces.amps = semis, amps
  local args = {}
  for k = 1, 6 do args[k] = semis[k] or 0 end
  for k = 1, 6 do args[k + 6] = amps[k] or 0 end
  engine.voces(table.unpack(args))
end

-- MIDI: cada CC desde el "CC inicial" mueve uno de estos, en orden
local MIDI_CC = {
  "cruce", "agudos", "estab", "glide", "registro", "intervalo", "acorde", "res_dur",
  "res_mezcla", "brillo", "cuerpo", "blur_cant", "blur_mezcla", "rev_dur", "rev_mezcla", "graves",
  "lfo1_prof", "lfo2_prof", "lfo3_prof", "lfo1_vel", "lfo2_vel", "lfo3_vel",
  "fijar", "modo", "res_on", "blur_cong", "rev_on", "tipo",
}
local midi_dispositivo = nil
local aviso, aviso_vida = "", 0

local function recibir_midi(data)
  local msg = midi.to_msg(data)
  if msg.type ~= "cc" then return end
  local canal = params:get("midi_canal")
  if canal > 1 and msg.ch ~= canal - 1 then return end
  local id = MIDI_CC[msg.cc - params:get("midi_cc") + 1]
  if id == nil then return end
  local p = params:lookup_param(id)
  if p.controlspec then
    params:set_raw(id, msg.val / 127)
  elseif #p.options > 2 then
    params:set(id, math.min(#p.options, math.floor(msg.val / 128 * #p.options) + 1))
  elseif params:get("midi_botones") == 1 then
    params:set(id, msg.val >= 64 and 2 or 1)
  elseif msg.val >= 64 then
    params:set(id, params:get(id) == 2 and 1 or 2)
  end
  aviso = "CC" .. msg.cc .. " " .. p.name .. " " .. params:string(id)
  aviso_vida = 1.5
end

local function conectar_midi(n)
  if midi_dispositivo then midi_dispositivo.event = nil end
  midi_dispositivo = midi.connect(n)
  midi_dispositivo.event = recibir_midi
end

local function agregar_parametros()
  params:add_separator("resonar_titulo", "RESONAR " .. VERSION)

  grupo("resonar_entrada", "ENTRADA Y SALIDA", 3)
  control("entrada", "entrada", cs(0, 2, "lin", 0.01, 1), pct, "inLevel")
  opcion("mono", "entrada mono (izq.)", { "no", "sí" }, 1, "inMono")
  control("salida", "salida", cs(0, 2, "lin", 0.01, 1), pct, "outLevel")

  grupo("resonar_bandas", "BANDAS", 3, "bandas")
  control("cruce", "cruce", cs(200, 8000, "exp", 0, 1500, "Hz"), hz, "xover")
  control("graves", "graves", cs(0, 1.5, "lin", 0.01, 1), pct, "lowLevel")
  control("agudos", "agudos", cs(0, 1.5, "lin", 0.01, 1), pct, "highLevel")

  grupo("resonar_nota", "NOTA", 8, "nota")
  control("estab", "estabilidad", cs(0.1, 10, "exp", 0, 1.5), seg, "estab")
  control("glide", "deslizamiento", cs(0.05, 30, "exp", 0, 4), seg, "glide")
  opcion("cuantizar", "cuantizar", { "no", "semitonos" }, 2, "quant")
  control("claridad", "claridad mínima", cs(0.5, 0.99, "lin", 0.01, 0.85), pct, "claridad")
  control("umbral", "nivel mínimo", cs(0.001, 0.2, "exp", 0, 0.01), function(p)
    return string.format("%.1f dB", 20 * math.log(p:get(), 10)) end, "umbral")
  control("afinacion", "afinación", cs(-1, 1, "lin", 0.01, 0, "st"), function(p)
    return string.format("%+d c", math.floor(p:get() * 100 + 0.5)) end, "afinacion")
  params:add_option("fijar", "fijar nota", { "no", "sí" }, 1)
  registrar("fijar", function(v) engine.fijar(v - 1) end)
  control("registro", "registro", cs(-3, 2, "lin", 1, 0, "", 1 / 5), function(p)
    return string.format("%+d 8va", math.floor(p:get() + 0.5)) end, "registro")

  grupo("resonar_armonia", "ARMONÍA", 3, "armonía")
  local nombres_int, nombres_ac = {}, {}
  for i, v in ipairs(INTERVALOS) do nombres_int[i] = v[2] end
  for i, v in ipairs(ACORDES) do nombres_ac[i] = v[1] end
  params:add_option("modo", "modo", { "intervalo", "acorde" }, 1)
  registrar("modo", actualizar_voces)
  params:add_option("intervalo", "intervalo", nombres_int, 10)
  registrar("intervalo", actualizar_voces)
  params:add_option("acorde", "acorde", nombres_ac, 1)
  registrar("acorde", actualizar_voces)

  grupo("resonar_res", "RESONADOR", 6, "res.")
  opcion("res_on", "resonador", { "apagado", "encendido" }, 2, "resOn")
  opcion("tipo", "tipo", { "campana", "cuerda" }, 1, "resType")
  control("res_dur", "duración", cs(0.3, 30, "exp", 0, 6), seg, "resDecay")
  control("res_mezcla", "mezcla", cs(0, 1, "lin", 0.01, 0.7), pct, "resMix")
  control("brillo", "brillo", cs(200, 12000, "exp", 0, 5000), hz, "resBright")
  control("cuerpo", "cuerpo", cs(0.1, 4, "exp", 0, 1), pct, "resGain")

  grupo("resonar_blur", "DIFUMINADO", 4, "difum.")
  opcion("blur_on", "difuminado", { "apagado", "encendido" }, 2, "blurOn")
  control("blur_cant", "cantidad", cs(0, 1, "lin", 0.01, 0.5), pct, "blurAmt")
  control("blur_mezcla", "mezcla", cs(0, 1, "lin", 0.01, 0.7), pct, "blurMix")
  opcion("blur_cong", "congelar", { "no", "sí" }, 1, "blurFreeze")

  grupo("resonar_rev", "REVERB", 4, "reverb")
  opcion("rev_on", "reverb", { "apagado", "encendido" }, 2, "revOn")
  control("rev_dur", "duración", cs(1, 60, "exp", 0, 10), seg, "revTime")
  control("rev_amort", "amortiguación", cs(0, 1, "lin", 0.01, 0.5), pct, "revDamp")
  control("rev_mezcla", "mezcla", cs(0, 1, "lin", 0.01, 0.35), pct, "revMix")

  -- los LFO: primero sus propios controles, que también son destinos
  for i = 1, LFOS do
    grupo("resonar_lfo" .. i, "LFO " .. i, 4, "LFO" .. i)
    params:add_option("lfo" .. i .. "_destino", "destino", { "ninguno" }, 1)
    params:add_option("lfo" .. i .. "_forma", "forma", FORMAS, i == 3 and 3 or 1)
    registrar("lfo" .. i .. "_forma", function() end)
    params:add_control("lfo" .. i .. "_vel", "velocidad",
      cs(0.002, 4, "exp", 0, ({ 0.05, 0.013, 0.02 })[i], "Hz"), lento)
    registrar("lfo" .. i .. "_vel", function(v) lfo[i].vel = v end)
    params:add_control("lfo" .. i .. "_prof", "profundidad", cs(0, 1, "lin", 0.01, 0), pct)
    registrar("lfo" .. i .. "_prof", function(v) lfo[i].prof = v end)
  end
  -- ya están todos los destinos: se llenan las listas
  local nombres = { "ninguno" }
  for _, id in ipairs(MODULABLES) do table.insert(nombres, LARGO[id]) end
  for i = 1, LFOS do
    local p = params:lookup_param("lfo" .. i .. "_destino")
    p.options = nombres
    p.count = #nombres
    local anterior = nil
    params:set_action("lfo" .. i .. "_destino", function()
      -- lo que dejó de modularse vuelve a su valor
      if anterior then aplicar(anterior) end
      anterior = destino(i)
    end)
  end

  grupo("resonar_midi", "MIDI", 4)
  local disp = {}
  for i = 1, 16 do
    local v = midi.vports[i]
    disp[i] = i .. ": " .. ((v and v.name) or "-")
  end
  params:add_option("midi_disp", "dispositivo", disp, 1)
  params:set_action("midi_disp", conectar_midi)
  local canales = { "todos" }
  for i = 1, 16 do canales[i + 1] = tostring(i) end
  params:add_option("midi_canal", "canal", canales, 1)
  params:add_number("midi_cc", "CC inicial", 0, 127 - #MIDI_CC + 1, 20)
  params:add_option("midi_botones", "interruptores", { "mantener", "alternar" }, 1)
end

-- ===========================================================================
-- páginas
-- ===========================================================================
local function alternar(id)
  return function() params:set(id, params:get(id) == 2 and 1 or 2) end
end

local PAGINAS = {
  { nombre = "BANDAS", e2 = "cruce", e3 = "agudos" },
  { nombre = "NOTA", e2 = "estab", e3 = "glide", k2 = alternar("cuantizar"),
    estado = function() return params:get("cuantizar") == 2 and "semitonos" or "libre" end },
  { nombre = "ARMONIA", e2 = "registro",
    e3 = function() return params:get("modo") == 1 and "intervalo" or "acorde" end,
    k2 = alternar("modo"), estado = function() return params:string("modo") end },
  { nombre = "RESONADOR", e2 = "res_dur", e3 = "res_mezcla", k2 = alternar("res_on"), on = "res_on" },
  { nombre = "TIMBRE", e2 = "brillo", e3 = "cuerpo", k2 = alternar("tipo"),
    estado = function() return params:string("tipo") end },
  { nombre = "DIFUMINADO", e2 = "blur_cant", e3 = "blur_mezcla", k2 = alternar("blur_cong"),
    estado = function() return params:get("blur_cong") == 2 and "CONG." or "" end },
  { nombre = "REVERB", e2 = "rev_dur", e3 = "rev_mezcla", k2 = alternar("rev_on"), on = "rev_on" },
}
for i = 1, LFOS do
  table.insert(PAGINAS, {
    nombre = "LFO " .. i, lfo = i,
    e2 = function() return vista_lfo[i] == 1 and ("lfo" .. i .. "_destino") or ("lfo" .. i .. "_vel") end,
    e3 = function() return vista_lfo[i] == 1 and ("lfo" .. i .. "_prof") or ("lfo" .. i .. "_forma") end,
    k2 = function() vista_lfo[i] = 3 - vista_lfo[i] end,
  })
end
table.insert(PAGINAS, { nombre = "SALIDA", e2 = "entrada", e3 = "salida" })

local function id_de(x) return type(x) == "function" and x() or x end

-- ===========================================================================
-- pantalla: glifos que caen y respiran con la entrada, y en el centro
-- la nota con un anillo por cada resonador, que vibra
-- ===========================================================================
local GLIFOS = {
  "~", "~", "^", "*", "+", ":", ";", "'", "`", ".", ".", "o", "0", "1",
  "/", "\\", "|", "<", ">", "=", "%", "x", "v", "-", "_", "(", ")", "{", "}",
}
local COLUMNAS = 16
local lluvia, ondas = {}, {}
local t, energia, fondo, destello = 0, 0, 0, 0

local function glifo() return GLIFOS[math.random(#GLIFOS)] end

local function nueva_columna(c, arriba)
  local col = lluvia[c] or { chars = {} }
  col.x = (c - 1) * 8 + 2
  col.y = arriba and -math.random(0, 40) or math.random(-20, 70)
  col.vel = 0.3 + math.random() * 0.9
  col.largo = math.random(3, 8)
  for k = 1, 8 do col.chars[k] = glifo() end
  lluvia[c] = col
end
for c = 1, COLUMNAS do nueva_columna(c, false) end

local function animar(dt)
  t = t + dt
  local nivel = math.min(1, math.max(in_l, in_r) * 3)
  if nivel > 0.08 and nivel > energia * 1.8 + 0.05 then
    destello = 1
    if #ondas < 4 then table.insert(ondas, { r = 21, vida = 1 }) end
  end
  energia = energia + (nivel - energia) * (nivel > energia and 0.35 or 0.06)
  fondo = fondo + (energia - fondo) * 0.02
  destello = destello * 0.88
  aviso_vida = math.max(0, aviso_vida - dt)
  for c = 1, COLUMNAS do
    local col = lluvia[c]
    col.y = col.y + col.vel * (0.15 + energia * 3 + destello * 2) * dt * 20
    if col.y - col.largo * 8 > 64 then nueva_columna(c, true) end
    if math.random() < 0.03 + energia * 0.4 then col.chars[math.random(col.largo)] = glifo() end
  end
  for i = #ondas, 1, -1 do
    local o = ondas[i]
    o.r = o.r + 1.5 + energia * 3
    o.vida = o.vida - 0.04
    if o.vida <= 0 then table.remove(ondas, i) end
  end
end

local function dibujar_lluvia()
  local respira = (0.5 + 0.5 * math.sin(t * 0.4)) * (0.4 + fondo * 2)
  for c = 1, COLUMNAS do
    local col = lluvia[c]
    local dx = math.sin(t * 0.5 + c * 0.7) * energia * 5 + (math.random() * 2 - 1) * destello * 2
    for k = 0, col.largo - 1 do
      local y = math.floor(col.y - k * 8)
      if y > 0 and y < 72 then
        local brillo = (1 + respira * 2 + destello * 8) * (1 - k / col.largo)
        if k == 0 then brillo = brillo + 1 + energia * 3 end
        brillo = math.floor(math.min(brillo, 10))
        if brillo > 0 then
          screen.level(brillo)
          screen.move(math.floor(col.x + dx * (1 + k * 0.2)), y)
          screen.text(col.chars[k + 1])
        end
      end
    end
  end
end

local function rotulo(x, y, txt, nivel, derecha)
  local w = screen.text_extents(txt)
  local x0 = derecha and (x - w) or x
  screen.level(0)
  screen.rect(x0 - 1, y - 6, w + 2, 8)
  screen.fill()
  screen.level(nivel)
  screen.move(x, y)
  if derecha then screen.text_right(txt) else screen.text(txt) end
end

-- los resonadores: un anillo por voz, más grande cuanto más agudo,
-- que vibra con tantos lóbulos como su número de voz
local function dibujar_anillos()
  local cx, cy = 64, 27
  for _, o in ipairs(ondas) do
    screen.level(math.max(1, math.floor(o.vida * 7)))
    screen.circle(cx, cy, o.r)
    screen.stroke()
  end
  screen.level(0)
  screen.circle(cx, cy, 21)
  screen.fill()
  local res_on = params:get("res_on") == 2
  for k, s in ipairs(voces.semis) do
    local base = 11 + (s + 12) / 48 * 8
    local lobulos = k + 2
    local amp = (res_on and 1 or 0.3) * (energia * 2.5 + destello * 1.5)
    screen.level(math.max(1, math.min(15, math.floor((res_on and 4 or 1) + energia * 8 + destello * 4))))
    local N = 40
    for j = 0, N do
      local a = j / N * 2 * math.pi
      local r = base + amp * math.sin(lobulos * a + t * (0.7 + k * 0.45))
      local x, y = cx + math.cos(a) * r, cy + math.sin(a) * r
      if j == 0 then screen.move(x, y) else screen.line(x, y) end
    end
    screen.stroke()
  end
end

function redraw()
  screen.clear()
  screen.font_face(1)
  screen.font_size(8)
  local pg = PAGINAS[pagina]
  local fija = params:get("fijar") == 2

  dibujar_lluvia()
  dibujar_anillos()

  -- la nota, en el centro del cuenco
  local txt = nombre_nota(nota)
  local w = screen.text_extents(txt)
  screen.level(0)
  screen.rect(64 - w / 2 - 1, 22, w + 2, 9)
  screen.fill()
  screen.level(fija and 15 or (seguro > 0.5 and 12 or 4))
  screen.move(64, 29)
  screen.text_center(txt)
  if fija then rotulo(127, 24, "FIJA", 15, true) end

  -- arriba: página y su estado
  rotulo(1, 7, pg.nombre .. " " .. pagina .. "/" .. #PAGINAS, 15)
  if pg.on then
    local on = params:get(pg.on) == 2
    rotulo(127, 7, on and "ON" or "off", on and 15 or 4, true)
  elseif pg.estado then
    rotulo(127, 7, pg.estado(), 15, true)
  elseif pg.lfo then
    rotulo(127, 7, vista_lfo[pg.lfo] == 1 and "K2: vel/forma" or "K2: destino", 4, true)
  end
  if aviso_vida > 0 then
    rotulo(127, 15, aviso, math.min(15, math.floor(aviso_vida * 12)), true)
  end

  -- E2 y E3
  local id2, id3 = id_de(pg.e2), id_de(pg.e3)
  rotulo(1, 48, params:lookup_param(id2).name, 5)
  rotulo(127, 48, params:lookup_param(id3).name, 5, true)
  rotulo(1, 56, params:string(id2), 15)
  rotulo(127, 56, params:string(id3), 15, true)

  -- abajo: qué está encendido y K3
  local x = 1
  for _, m in ipairs({ { "RES", "res_on" }, { "DIF", "blur_on" }, { "REV", "rev_on" } }) do
    rotulo(x, 64, m[1], params:get(m[2]) == 2 and 15 or 3)
    x = x + 18
  end
  rotulo(127, 64, "K3 fijar", fija and 15 or 3, true)

  screen.update()
end

-- ===========================================================================
-- norns
-- ===========================================================================
local function escuchar(nombre, f)
  local p = poll.set(nombre)
  p.time = 1 / 15
  p.callback = f
  p:start()
end

function init()
  agregar_parametros()
  params:read()
  params:bang()

  escuchar("nota", function(v) nota = v end)
  escuchar("seguro", function(v) seguro = v end)
  escuchar("amp_in_l", function(v) in_l = v end)
  escuchar("amp_in_r", function(v) in_r = v end)

  -- los LFO, 30 veces por segundo
  clock.run(function()
    local dt = 1 / 30
    while true do
      clock.sleep(dt)
      avanzar_lfos(dt)
      local hechos = {}
      for i = 1, LFOS do
        local id = destino(i)
        if id and not hechos[id] then
          aplicar(id)
          hechos[id] = true
        end
      end
    end
  end)

  clock.run(function()
    while true do
      clock.sleep(1 / 15)
      animar(1 / 15)
      redraw()
    end
  end)
end

function enc(n, d)
  local pg = PAGINAS[pagina]
  if n == 1 then
    pagina = util.clamp(pagina + d, 1, #PAGINAS)
  elseif n == 2 then
    params:delta(id_de(pg.e2), d)
  elseif n == 3 then
    params:delta(id_de(pg.e3), d)
  end
  redraw()
end

function key(n, z)
  if z == 0 then return end
  local pg = PAGINAS[pagina]
  if n == 2 and pg.k2 then
    pg.k2()
  elseif n == 3 then
    params:set("fijar", params:get("fijar") == 2 and 1 or 2)
  end
  redraw()
end

function cleanup()
  params:write()
end
