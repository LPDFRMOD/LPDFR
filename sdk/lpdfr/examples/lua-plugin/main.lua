-- An example LPDFR plugin as a Lua mod (ViceMenu's Lua, ViceHook 0.12.0 or newer). Everything goes over ViceHook's
-- event bus (docs/SDK.md, "Events"); entities come as text ("AAAA:BBBB") and are handed back the same way.
-- It:
--   - writes what LPDFR is doing in the log as the status changes;
--   - asks dispatch for an ambulance a few seconds after shots are fired, once per 10-99;
--   - gives everyone arrested on a call a second charge if they ran from the police;
--   - shows a report card when a court case is decided.
-- Put this folder in scripts\ beside ViceMenu.asi.

local fled = {} -- people who were in a pursuit this shift, by entity text

vh.on("lpdfr.ready", function(_, v)
  vh.log("LPDFR " .. tostring(v.version) .. " is ready (plugin API " .. tostring(v.api) .. ")")
  vh.emit("lpdfr.status.get", {}) -- LPDFR answers with lpdfr.status
end)

vh.on("lpdfr.status", function(_, v)
  vh.log("LPDFR status: " .. tostring(v.name) .. " in " .. tostring(v.district))
end)

vh.on("lpdfr.shots_fired", function()
  vh.emit("lpdfr.radio", {text = "All units, EMS is staging nearby for the shooting."})
  vh.emit("lpdfr.backup.request", {type = "ems"})
end)

vh.on("lpdfr.pursuit.started", function(_, v)
  if v.ped then fled[v.ped] = true end
end)

vh.on("lpdfr.ped.arrested", function(_, v)
  if v.ped and fled[v.ped] then
    vh.emit("lpdfr.ped.charge", {ped = v.ped, charge = "Resisting arrest by flight"})
  end
end)

vh.on("lpdfr.court.verdict", function(_, v)
  vh.emit("lpdfr.report", {tag = "Example", title = tostring(v.name), body = tostring(v.outcome)})
end)

vh.on("lpdfr.duty.off", function()
  fled = {}
end)
