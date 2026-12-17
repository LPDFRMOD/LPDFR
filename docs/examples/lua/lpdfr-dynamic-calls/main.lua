-- LPDFR dynamic calls: an example Lua mod for the LPDFR callout API (docs/CALLOUTS.md).
-- Every few minutes it makes up a fresh "be on the lookout" call: a crime, a car, a colour, how the
-- suspect behaves and a twist, all picked at random. It registers the call with LPDFR and asks
-- dispatch to offer it. Put this folder in scripts\ beside ViceMenu.asi.

local crimes = {
  {what = "an armed robbery", flee = 70, fight = 20, armed = 60, code = 3},
  {what = "a hit and run", flee = 80, fight = 0, armed = 0, code = 3},
  {what = "a string of car break-ins", flee = 60, fight = 10, armed = 10, code = 2},
  {what = "a domestic assault", flee = 50, fight = 30, armed = 20, code = 3},
  {what = "an unpaid tab at a bar", flee = 40, fight = 10, armed = 0, code = 2},
  {what = "a kidnapping attempt", flee = 75, fight = 20, armed = 50, code = 3},
}
local colours = {"black", "white", "silver", "red", "dark blue", "green", "gold"}
local cars = {"sedan", "pickup", "SUV", "coupe", "minivan", "sports car"}
local twists = {
  "event=stopped 30% -> flee",
  "event=stopped 20% -> fight",
  "event=after:20 25% -> accomplice:flee",
  "event=arrive -> radio:Caller is still following the vehicle.",
  "event=stopped -> say:I didn't do anything! You've got the wrong car!",
}

local function pick(list) return list[math.random(#list)] end

local n = 0
local function makeCall()
  n = n + 1
  local crime, colour, car = pick(crimes), pick(colours), pick(cars)
  local id = "bolo_" .. n
  local comply = math.max(5, 100 - crime.flee - crime.fight)
  local ini = table.concat({
    "[" .. id .. "]",
    "title=BOLO: " .. colour .. " " .. car,
    "details=Be on the lookout for a " .. colour .. " " .. car .. " wanted in " .. crime.what .. ", last seen in {district}.",
    "kind=driver",
    "comply=" .. comply,
    "flee=" .. crime.flee,
    "fight=" .. crime.fight,
    "armed=" .. crime.armed,
    "code=" .. crime.code,
    "weight=0", -- only offered when this mod asks, never by LPDFR's own dispatch
    pick(twists),
  }, "\n")
  vh.emit("lpdfr.callouts.register", {source = "LPDFR dynamic calls", ini = ini})
  vh.emit("lpdfr.callouts.offer", {id = id})
end

vh.on("lpdfr.callout.refused", function(_, v)
  vh.log("dynamic call " .. tostring(v.id) .. " not offered: " .. tostring(v.why))
end)

vh.on("lpdfr.callout.ended", function(_, v)
  if v.id and v.id:sub(1, 5) == "bolo_" then
    vh.log("BOLO " .. v.id .. " ended: " .. tostring(v.outcome))
    vh.emit("lpdfr.callouts.remove", {id = v.id}) -- one use each
  end
end)

-- About one new call every four minutes (LPDFR refuses while you're off duty or busy, and that's fine).
vh.every(60 * 1000, function()
  if math.random(4) == 1 then makeCall() end
end)
