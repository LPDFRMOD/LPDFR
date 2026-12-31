// Voice: hold the push-to-talk button (K on the keyboard, the right stick click R3 on a pad; lpdfr.ini voice_key / voice_pad) and
// speak. Radio commands go to dispatch ("requesting backup", "show me ten six", "shots fired"...), and while
// someone is in front of you (or the driver you stopped) you talk to them: "license and registration", "step
// out of the vehicle", "hands up", "you're under arrest", and any question on their questions page, said as
// written ("How much have you had to drink tonight?").
//
// Recognition is Windows' own speech recogniser (SAPI, offline, English), listening only while the button is held, for a
// fixed list of phrases built each time you press it (so it knows the questions for the person you face). The
// recogniser runs on its own thread; what it heard is carried out on the script thread. With free speech on, what the
// list didn't get goes through the list a second time, alone (SecondLook).
// lpdfr.ini: voice = 0 turns it off; voice_min_confidence (0-1, default 0.3); voice_log_speech = 1 writes what free
// speech heard in lpdfr.log (off by default: it's whatever was said in the room, and logs get shared).
#include "police.h"
#include "codefour.h"
#include "evidencescene.h"
#include "radio.h"
#include "input.h"
#include "hud.h"

#include <sapi.h>

#include <atomic>
#include <mutex>

namespace transport
{
// (transport.cpp) TRUE while the unit that is coming can still be sent back: nobody is in its car yet.
bool canCancel();
void cancel();
}

namespace voice
{
namespace
{
// SAPI GUIDs written out (no import library), from sapi53.h.
const GUID kClsidInprocReco = {0x41b89b6b, 0x9399, 0x11d2, {0x96, 0x23, 0x00, 0xc0, 0x4f, 0x8e, 0xe6, 0x28}};
const GUID kIidRecognizer = {0xc2b5f241, 0xdaa0, 0x4507, {0x9e, 0x16, 0x5a, 0x1e, 0xaa, 0x2b, 0x7a, 0x5c}};
const GUID kClsidAudioIn = {0xcf3d2e50, 0x53f2, 0x11d2, {0x96, 0x0c, 0x00, 0xc0, 0x4f, 0x8e, 0xe6, 0x28}};
const GUID kClsidTokenCategory = {0xa910187f, 0x0c7a, 0x45ac, {0x92, 0xcc, 0x59, 0xed, 0xaf, 0xb7, 0x7b, 0x53}};
const GUID kIidTokenCategory = {0x2d3d3845, 0x39af, 0x4850, {0xbb, 0xf9, 0x40, 0xb4, 0x97, 0x80, 0x01, 0x1d}};
const GUID kClsidToken = {0xef411752, 0x3736, 0x4cb4, {0x9c, 0x8c, 0x8e, 0xf4, 0xcc, 0xb5, 0x8e, 0xfe}};
const GUID kIidToken = {0x14056589, 0xe16c, 0x11d2, {0xbb, 0x90, 0x00, 0xc0, 0x4f, 0x8e, 0xe6, 0xc0}};
const IID kIidUnknown = {0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

// ---- Commands ----
// Every phrase can also start with an opener ("dispatch", "control"... on the radio; "sir", "hey", "okay"...
// to a person) and end with a closer ("please", "over", "right now"...): see kRadioOpeners and the others.
enum Cmd
{
  // radio
  kBackup3,
  kBackup2,
  kSwat,
  kAir,
  kEms,
  kTransport,
  kTow,
  kShots,
  kBusy,
  kAvailable,
  kCode4,
  kCancel,
  kRespond,
  kDecline,
  kOnScene,
  kPursuitUnits,
  kStopTraffic,
  kOpenRoad,
  kTrafficStop,
  kRunPlate,
  kRunName,
  kAck,
  kRadar,
  kRadarOn,
  kRadarOff,
  kRadarLock,
  kLookScene,
  kBagIt,
  kLightOut,
  kLightAway,
  kCallBack,
  kNotes,
  kSpikes,
  kSpikesHere,
  kRoadblock,
  kPit,
  kK9,
  kDogAfter,
  kDogSniff,
  kDogStay,
  kDogHeel,
  kRadioCount,
  // the person in front of you (100+)
  kPersonBase = 100,
  // questions (1000 + index)
  kQuestionBase = 1000
};

const std::vector<const char*> kRadioOpeners = {
    "dispatch", "control", "central", "radio", "hey dispatch", "okay dispatch", "dispatch this is", "dispatch be advised",
    "be advised", "all units", "any units", "requesting"};
const std::vector<const char*> kRadioClosers = {
    "please", "over", "to my location", "at my location", "to my twenty", "now", "right now", "asap", "immediately",
    "thank you", "thanks", "over and out", "copy", "code three", "please and thank you"};
const std::vector<const char*> kPersonOpeners = {
    "sir", "ma'am", "miss", "hey", "hey you", "okay", "alright", "all right", "listen", "look", "police", "excuse me",
    "hello", "hi", "good evening", "good afternoon", "good morning", "buddy", "pal", "partner", "my friend", "now",
    "so", "well", "yeah", "hey there", "okay sir", "okay ma'am", "alright sir", "alright ma'am"};
const std::vector<const char*> kPersonClosers = {
    "please", "now", "right now", "sir", "ma'am", "for me", "for me please", "please sir", "please ma'am", "buddy",
    "pal", "thank you", "thanks", "okay", "alright", "real quick", "immediately", "slowly", "nice and slow",
    "if you would", "when you're ready", "go ahead"};

struct RadioCmd
{
  Cmd id;
  std::vector<const char*> phrases;
};
const std::vector<RadioCmd>& radioCmds()
{
  static const std::vector<RadioCmd> k = {
      {kBackup3,
       {"backup", "request backup", "requesting backup", "send backup", "send me backup", "I need backup",
        "I need some backup", "need backup", "get me backup", "can I get backup", "can I get some backup",
        "can I get a unit", "send a unit", "send me a unit", "send another unit", "send me another unit",
        "I need another unit", "I need units", "I need more units", "send more units", "requesting additional units",
        "additional units", "requesting assistance", "I need assistance", "send help", "I need help",
        "backup code three", "code three backup", "requesting backup code three", "send backup code three",
        "units code three", "send units code three", "requesting code three backup", "emergency backup",
        "requesting emergency backup", "send cover", "I need cover", "requesting cover", "officer requesting backup",
        "can you send backup", "could you send backup", "can someone come help", "need a unit here"}},
      {kBackup2,
       {"backup code two", "code two backup", "requesting backup code two", "send backup code two",
        "send a unit code two", "requesting a unit code two", "code two", "non emergency backup", "send a unit no rush",
        "no lights and sirens", "send a unit without lights", "requesting a cover unit code two",
        "I need a unit code two", "routine backup"}},
      {kSwat,
       {"swat", "request swat", "requesting swat", "send swat", "send in swat", "I need swat", "get me swat",
        "send the swat team", "requesting the swat team", "requesting tactical", "send tactical",
        "requesting a tactical unit", "I need tactical", "send the tactical team", "send the heavy team",
        "requesting special response", "send s w a t", "request s w a t"}},
      {kAir,
       {"air support", "request air support", "requesting air support", "send air support", "I need air support",
        "send the helicopter", "send a helicopter", "requesting a helicopter", "I need a helicopter", "send the chopper",
        "requesting the chopper", "get the chopper up", "get a bird up", "get the bird up", "send the bird",
        "requesting an air unit", "send an air unit", "send air one", "requesting air one", "air one",
        "I need eyes in the sky", "send the eye in the sky", "requesting aerial support"}},
      {kEms,
       {"ems", "request ems", "requesting ems", "send ems", "I need ems", "E M S", "request E M S",
        "requesting E M S", "send E M S", "I need E M S", "ambulance", "I need an ambulance", "send an ambulance",
        "requesting an ambulance", "get an ambulance", "get me an ambulance", "call an ambulance", "roll an ambulance",
        "requesting medical", "send medical", "I need medical", "requesting medical assistance", "send a medic",
        "I need a medic", "medic", "requesting paramedics", "send paramedics", "send the paramedics",
        "we have a person down", "person down", "we have injuries", "we have an injured person", "someone's hurt",
        "send fire and rescue", "requesting a bus", "send a bus", "I need a bus"}},
      {kTransport,
       {"request transport", "requesting transport", "send transport", "send a transport", "send a transport unit",
        "requesting a transport unit", "requesting prisoner transport", "I need a transport", "I need transport",
        "requesting a wagon", "send the wagon", "send a paddy wagon", "I need a prisoner transport",
        "one in custody", "suspect in custody", "I have one in custody", "I have a suspect in custody",
        "ten fifteen", "ten fifteen requesting transport", "prisoner in custody", "requesting pickup for a prisoner"}},
      {kTow,
       {"request a tow", "requesting a tow", "requesting a tow truck", "send a tow truck", "send a tow",
        "I need a tow truck", "I need a tow", "get me a tow truck", "call a tow truck", "send a wrecker",
        "requesting a wrecker", "I need a wrecker", "tow truck", "send a hook", "this vehicle needs to be towed",
        "requesting impound", "this car needs a tow"}},
      {kShots,
       {"shots fired", "shots fired shots fired", "shots fired officer needs assistance", "ten ninety nine",
        "ten double nine", "officer needs assistance", "officer needs help", "officer down", "officer in trouble",
        "I'm taking fire", "I'm under fire", "taking fire", "under fire", "they're shooting at me",
        "he's shooting at me", "she's shooting at me", "shots have been fired", "I've fired my weapon",
        "officer involved shooting", "shooting in progress", "gun gun gun", "he's got a gun", "she's got a gun",
        "suspect is armed", "suspect has a weapon", "send everyone", "all units respond", "ten thirty three",
        "emergency traffic", "I need help now", "help me"}},
      {kLookScene,
       {"look over the scene", "search the scene", "check the scene", "look for evidence", "search the area",
        "check for evidence", "look around the scene"}},
      {kBagIt,
       {"bag it", "bag that", "bag the evidence", "bagging evidence", "I'm bagging it", "I'm bagging the evidence",
        "collect the evidence", "collecting evidence", "pick up the evidence", "take that as evidence", "bag the gun",
        "bag the weapon", "bag the casings", "bag the knife", "bag the drugs", "swab the blood", "photograph the evidence",
        "photograph that"}},
      {kLightOut,
       {"flashlight", "flashlight out", "flashlight on", "get my flashlight out", "getting my flashlight out",
        "take out my flashlight", "take my flashlight out", "taking out my flashlight", "turn on my flashlight",
        "switch on my flashlight", "I need my flashlight", "I need some light"}},
      {kLightAway,
       {"flashlight away", "flashlight off", "put my flashlight away", "putting my flashlight away", "put away my flashlight",
        "turn off my flashlight", "switch off my flashlight"}},
      {kCallBack,
       {"call the caller back", "get the caller back on the line", "call back the caller", "ring the caller back",
        "can you call the caller back", "what else did the caller say", "contact the caller"}},
      {kNotes,
       {"case notes", "check my notes", "show my case notes", "open my notebook", "open the case notes"}},
      {kSpikes,
       {"spike strip", "spikes", "spike strip ahead", "requesting a spike strip", "requesting spikes", "I need a spike strip",
        "I need spikes", "deploy spikes", "deploy the spikes", "deploy a spike strip", "put down spikes", "put spikes down",
        "lay down spikes", "get spikes ahead of him", "get spikes ahead of them", "stop sticks", "requesting stop sticks"}},
      {kSpikesHere,
       {"lay a spike strip here", "laying a spike strip", "I'm laying a spike strip", "I'm laying spikes", "I'm putting spikes down here"}},
      {kRoadblock,
       {"roadblock", "roadblock ahead", "requesting a roadblock", "I need a roadblock", "set up a roadblock",
        "set up a roadblock ahead", "put a roadblock up ahead", "get a roadblock up ahead", "I need a roadblock up ahead"}},
      {kPit,
       {"requesting pit authorization", "request pit authorization", "requesting permission to pit", "permission to pit",
        "requesting a pit maneuver", "pit maneuver", "requesting pit", "can I pit him", "can I pit them", "am I clear to pit"}},
      {kK9,
       {"k nine unit", "canine unit", "requesting a k nine unit", "requesting a canine unit", "requesting k nine",
        "I need a k nine unit", "I need a k nine", "I need a canine unit", "send a k nine unit", "send a k nine",
        "send a canine unit", "requesting a dog unit", "send a dog unit"}},
      {kBusy,
       {"ten six", "show me ten six", "I'm ten six", "show me busy", "I'm busy", "show me out of service",
        "out of service", "I'm out of service", "hold my calls", "hold calls", "no calls", "show me unavailable",
        "I'm unavailable", "show me on a break", "I'm on break", "ten seven", "show me ten seven",
        "show me on a report", "I'm writing a report"}},
      {kAvailable,
       {"ten eight", "show me ten eight", "I'm ten eight", "show me available", "I'm available", "back in service",
        "show me back in service", "I'm back in service", "show me in service", "in service", "available for calls",
        "I'm available for calls", "ready for calls", "I'm ready for calls", "send me calls", "clear for calls",
        "show me clear", "I'm clear"}},
      {kCode4,
       {"code four", "show me code four", "I'm code four", "we're code four", "all units code four",
        "scene is code four", "situation is code four", "release the units", "release units", "release my units",
        "units can clear", "you can clear", "you guys can clear", "units are clear", "units can go back in service",
        "units return to patrol", "all units clear", "clear the scene", "situation under control",
        "everything's under control", "the scene is secure", "scene secure", "no further assistance needed",
        "no more units needed", "I'm good", "we're good here", "I've got it from here", "thanks for the help"}},
      {kCancel,
       {"cancel backup", "cancel my backup", "cancel the backup", "cancel units", "cancel the units", "disregard",
        "disregard backup", "disregard my last", "cancel that", "never mind", "belay that", "cancel cancel",
        "units disregard", "no longer needed", "stand down", "all units stand down"}},
      {kRespond,
       {"show me responding", "show me en route", "en route", "I'm en route", "responding", "I'm responding",
        "I'll take it", "I'll take the call", "I'll take that call", "I'll respond", "I'll handle it",
        "I'll handle that", "ten four en route", "ten four responding", "copy en route", "copy responding",
        "show me on the way", "on my way", "I'm on my way", "heading there now", "show me attached",
        "attach me to that call", "accept the call", "accepting the call", "I've got it", "I got it",
        "show me ten seventy six", "ten seventy six"}},
      {kDecline,
       {"decline", "decline the call", "decline that call", "unable to respond", "I'm unable to respond",
        "I can't take it", "I can't take that call", "give it to another unit", "send another unit to that",
        "negative", "negative I'm busy", "pass on that call", "I'll pass"}},
      {kOnScene,
       {"on scene", "show me on scene", "I'm on scene", "arrived on scene", "I've arrived", "ten ninety seven",
        "show me ten ninety seven", "ten twenty three", "show me ten twenty three", "I'm here", "arriving on scene",
        "I'm at the location", "on location", "show me on location"}},
      {kPursuitUnits,
       {"in pursuit", "I'm in pursuit", "we're in pursuit", "pursuit", "requesting units for the pursuit",
        "send pursuit units", "I need pursuit units", "suspect is fleeing", "suspect fleeing", "vehicle is fleeing",
        "the vehicle is not stopping", "he's not stopping", "she's not stopping", "failure to yield",
        "suspect failed to yield", "suspect is running", "suspect on foot", "foot pursuit", "I'm in foot pursuit",
        "vehicle pursuit", "I'm in a vehicle pursuit", "he's running", "she's running", "they're running",
        "suspect took off", "join the pursuit", "units join the pursuit", "ten eighty", "show me ten eighty",
        "I need units to box him in", "send units to intercept"}},
      {kStopTraffic,
       {"stop traffic", "hold traffic", "hold all traffic", "stop all traffic", "shut down the road",
        "shut the road down", "close the road", "block the road", "block traffic", "traffic break",
        "give me a traffic break", "start a traffic break", "lock down the road", "close the street",
        "shut down traffic", "freeze traffic"}},
      {kOpenRoad,
       {"open the road", "reopen the road", "open traffic", "resume traffic", "release traffic", "let traffic go",
        "let traffic through", "let them through", "open the street", "road is open", "traffic can go",
        "end the traffic break", "clear the traffic break"}},
      {kTrafficStop,
       {"traffic stop", "making a traffic stop", "I'm making a traffic stop", "show me on a traffic stop",
        "ten thirty eight", "show me ten thirty eight", "pulling this vehicle over", "pulling them over",
        "I'm pulling this car over", "initiating a traffic stop", "conducting a traffic stop", "lighting them up",
        "I'm lighting this one up"}},
      {kRunPlate,
       {"run a plate", "run this plate", "run plates", "can you run a plate", "ten twenty eight on this vehicle",
        "check this plate", "is this vehicle stolen", "run the vehicle", "check the vehicle", "registration check"}},
      {kRunName,
       {"run a name", "run this name", "run them", "run this person", "run him", "run her",
        "check for warrants", "check them for warrants", "ten twenty nine", "is he wanted", "is she wanted",
        "are they wanted", "warrant check", "run a warrant check", "run their ID", "check their ID",
        "ten twenty seven", "license check", "run the license"}},
      {kAck,
       {"ten four", "copy", "copy that", "copy dispatch", "roger", "roger that", "affirmative", "understood",
        "acknowledged", "received", "loud and clear", "ten four dispatch", "okay dispatch"}},
      {kRadar,
       {"radar", "toggle radar"}},
      {kRadarOn,
       {"radar on", "turn on the radar", "turn the radar on", "switch on the radar", "switch the radar on",
        "start the radar"}},
      {kRadarOff,
       {"radar off", "turn off the radar", "turn the radar off", "switch off the radar", "switch the radar off",
        "stop the radar"}},
      {kRadarLock,
       {"lock it", "lock him", "lock her", "lock the radar", "lock radar", "lock that car", "lock the target",
        "radar lock", "unlock the radar", "release the lock", "clear the lock", "lock that speed"}},
  };
  return k;
}

// What your K9 partner listens to, while it's with you (its name in front or not).
const std::vector<RadioCmd>& dogCmds()
{
  static const std::vector<RadioCmd> k = {
      {kDogAfter,
       {"get them", "go get them", "get him", "go get him", "get her", "go get her", "send the dog", "release the dog",
        "send in the dog", "fetch them", "bring them down"}},
      {kDogSniff,
       {"sniff the car", "sniff it", "go sniff", "sniff the vehicle", "sniff around", "sniff them", "find it", "find the drugs",
        "send the dog round the car", "run the dog round the car"}},
      {kDogStay, {"stay", "sit", "sit down boy", "good dog stay", "wait here boy"}},
      {kDogHeel, {"heel", "come here boy", "come here girl", "come boy", "come girl", "here boy", "here girl", "back to me"}}};
  return k;
}

struct PersonCmd
{
  std::vector<const char*> phrases;
  std::vector<std::string> labels; // labels on the person page, the first one the page has now is run
};
const std::vector<PersonCmd>& personCmds()
{
  static const std::vector<PersonCmd> k = {
      {{"license and registration", "license registration and insurance", "license and insurance",
        "can I see your ID", "can I see some ID", "can I see your license", "can I see your driver's license",
        "let me see your license", "let me see your ID", "let me see some ID", "ID please", "ID", "I D",
        "I D please", "can I see your I D", "identification", "identification please", "show me your ID",
        "show me some ID", "do you have ID", "do you have any ID", "do you have identification",
        "can I get your ID", "can I get your license", "hand me your license", "hand me your ID", "papers please",
        "I need to see your ID", "I need your license", "driver's license", "what's your name", "what is your name",
        "who are you", "can I get your name", "give me your name", "what's your date of birth"},
       {"Ask for ID", "Ask for identification"}},
      {{"let me have a look at you", "let me take a look at you",
        "I'm going to take a look at your car", "let me look at your car"},
       {"Look them over"}},
      {{"step out of the vehicle", "step out of the car", "step outside the vehicle", "get out of the car",
        "get out of the vehicle", "out of the car", "out of the vehicle", "exit the vehicle", "exit the car",
        "step out", "get out", "come out of the car", "I need you to step out of the car",
        "I need you to step out of the vehicle", "can you step out of the car", "can you step out of the vehicle",
        "would you step out of the car", "go ahead and step out", "step out and face me", "get out now",
        "out of the car now", "open the door and step out"},
       {"Order out", "Order out of the vehicle"}},
      {{"code five", "code 5", "make it a code five", "make this a code five", "this is a code five", "code five stop",
        "felony stop", "make it a felony stop", "guns on the car"},
       {"Make it a Code 5 stop"}},
      {{"call off the code five", "cancel the code five", "code five is off", "guns down", "guns away", "holster your guns",
        "lower your guns", "stand down guys"},
       {"Call off the Code 5"}},
      {{"turn off the engine", "turn off the car", "turn the engine off", "turn the car off", "shut off the engine",
        "shut the engine off", "shut it off", "turn it off", "kill the engine", "cut the engine",
        "switch off the engine", "engine off", "turn off your vehicle", "turn your car off", "turn off the ignition",
        "keys on the dash", "put the keys on the dashboard", "toss the keys out the window"},
       {"Turn off the engine"}},
      {{"run the plate", "run the plates", "run the registration", "run the tags", "run their plate",
        "check the plate", "check the registration", "check the tags", "dispatch run a plate", "ten twenty eight",
        "is this car stolen"},
       {"Run the plate", "Run the registration"}},
      {{"search the vehicle", "search the car", "I'm going to search the car", "I'm going to search your vehicle",
        "I'm searching the vehicle", "let's search the car", "I need to search the car", "I'm going to look in the car",
        "pop the trunk", "open the trunk", "I'm checking the car", "vehicle search", "let me look in your car"},
       {"Search the vehicle"}},
      {{"hands up", "put your hands up", "get your hands up", "hands in the air", "put your hands in the air",
        "raise your hands", "show me your hands", "let me see your hands", "let me see them hands", "hands",
        "hands where I can see them", "keep your hands where I can see them", "don't move hands up", "freeze hands up",
        "get on the ground", "get down", "get down on the ground", "on the ground", "down on the ground",
        "lie down", "get on your knees", "on your knees", "drop the weapon", "drop it", "drop the gun",
        "drop the knife", "put the weapon down", "put it down", "put the gun down", "drop your weapon",
        "police don't move", "don't move", "do not move", "hands on your head", "put your hands on your head",
        "hands on the wheel", "keep your hands on the wheel", "hands on the steering wheel", "show your hands",
        "drop the bat", "drop the hammer", "drop whatever's in your hand", "drop it and put your hands up",
        "drop the weapon and put your hands up", "drop the gun and put your hands up", "drop the knife and put your hands up"},
       {"Hands up"}},
      {{"walk back to me", "walk backwards to me", "walk backwards", "walk backward", "walk back towards me",
        "walk backwards towards me", "walk towards me", "walk back", "turn around and walk back to me",
        "turn around and walk backwards", "turn around and walk backwards to me", "walk back to the sound of my voice",
        "walk backwards to the sound of my voice", "back up to me", "back up towards me", "keep walking back",
        "keep coming back", "hands up and walk back to me"},
       {"Walk back to me"}},
      {{"put your hands down", "you can put your hands down", "lower your hands", "you can lower your hands", "hands down"},
       {"Hands down"}},
      {{"pat down", "pat you down", "I'm going to pat you down", "I'm gonna pat you down", "let me pat you down",
        "turn around", "turn around for me", "turn around and face away from me", "face the car",
        "put your hands on the car", "hands on the car", "hands on the hood", "put your hands on the hood",
        "spread your legs", "I'm going to search you", "I'm gonna search you", "I'm searching you",
        "I'm going to check you for weapons", "let me check you for weapons", "frisk", "I'm going to frisk you",
        "empty your pockets", "turn out your pockets"},
       {"Pat down"}},
      {{"you're under arrest", "you are under arrest", "you're being arrested", "you are being arrested",
        "I'm arresting you", "I'm placing you under arrest", "you're going to jail", "you're going to jail today",
        "put your hands behind your back", "hands behind your back", "hands behind your head",
        "turn around put your hands behind your back", "place your hands behind your back", "cuff him", "cuff her",
        "cuff them", "you're done", "arrest", "you're coming with me", "you're being detained",
        "you are being detained", "I'm detaining you", "you're not free to go"},
       {"Arrest"}},
      {{"breathalyzer", "breath test", "blow into this", "blow in here", "I need you to blow into this",
        "I'm going to give you a breathalyzer", "take a breathalyzer", "take a breath test", "blow for me",
        "breathalyze", "let's do a breathalyzer", "I'm going to test your breath", "portable breath test"},
       {"Breathalyzer"}},
      {{"sobriety test", "field sobriety test", "let's do a sobriety test", "I'm going to give you a sobriety test",
        "I need you to do a sobriety test", "I'd like you to do a few tests for me", "I want you to do some tests for me",
        "follow the pen", "follow the pen with your eyes", "follow my pen", "follow my finger", "walk the line",
        "walk in a straight line", "I need you to walk in a straight line", "walk heel to toe", "stand on one leg"},
       {"Field sobriety test"}},
      {{"I'll let you off with a warning", "I'm letting you off with a warning", "this is just a warning",
        "this is a warning", "just a warning", "I'm giving you a warning", "I'll give you a warning",
        "consider this a warning", "verbal warning", "I'm giving you a verbal warning", "I'll let it slide",
        "I'll let it go this time", "don't let it happen again", "slow down next time", "be more careful"},
       {"Let go with a warning"}},
      {{"you're free to go", "you are free to go", "you can go", "you may go", "you can leave", "you're good to go",
        "you're all set", "you're good", "have a nice day", "have a good day", "have a good one", "have a good night",
        "drive safe", "drive safely", "be safe", "take care", "get out of here", "go on", "off you go",
        "that's all", "we're done here", "thank you for your time", "thanks for your cooperation", "carry on"},
       {"Release"}},
      {{"stop", "stop police", "police stop", "stop right there", "stop right now", "freeze", "freeze police",
        "police freeze", "hold it", "hold it right there", "halt", "wait", "wait right there", "stay right there",
        "don't go anywhere", "hey stop", "come here", "come over here", "can I talk to you", "can I speak with you",
        "I need to talk to you", "pull over", "pull over now", "pull the car over", "pull it over", "stop the car",
        "stop the vehicle", "pull to the side"},
       {"Stop", "Pull over", "Stop right there", "Stay there"}},
      {{"that's good right there", "that's far enough", "right there is good", "stop there", "pull in there",
        "that's good stop there", "park there", "park it there"},
       {"Stop right there", "Stay there"}},
      {{"move to a safer place", "drive to a safer place", "pull over somewhere safe", "pull over somewhere safer",
        "find somewhere safe to pull over", "stop somewhere safe", "this isn't a safe place to stop",
        "it's not safe to stop here", "you can't stop here", "don't stop here", "move up to the next parking lot",
        "pull into the parking lot", "pull into that parking lot", "pull into the next parking lot",
        "turn onto the next side street", "take the next right and stop", "turn off up ahead and stop",
        "get off the main road", "get off the highway", "take the next exit and stop", "move the car to a safer place",
        "keep going and find somewhere safe", "go somewhere safer"},
       {"Move to a safer place"}},
      {{"pull a little further ahead", "pull up a little", "pull up a bit", "pull forward", "pull forward a little",
        "move up a little", "move up a bit", "move the car up", "move forward a bit", "drive on a little",
        "a little further", "keep going a little", "go a bit further"},
       {"Pull a little further ahead"}},
      {{"follow my directions", "copy my car", "move when i move", "do what my car does", "move your vehicle the way i move mine",
        "drive the way i drive"},
       {"Copy my car"}},
      {{"follow me", "come with me", "walk with me", "this way", "come this way", "let's go", "let's walk",
        "come along", "follow behind me", "stay with me", "you're coming with me now"},
       {"Follow me"}},
      {{"stay here", "wait here", "stay put", "don't move from here", "stay where you are", "remain here",
        "sit tight", "wait right here", "stand here", "stand right there", "have a seat", "sit down",
        "sit on the curb", "take a seat on the curb", "stay there"},
       {"Stay here", "Stay there"}},
      {{"I've got you", "I got you", "I'm holding you", "I'm taking you", "grab him", "grab her", "escort",
        "I'll escort you", "come with me", "take him by the arm", "take her by the arm", "take them by the arm"},
       {"Take by the arm"}},
      {{"I'm letting go", "I'm letting go of you", "I'll let go of you", "let go of him", "let go of her"},
       {"Let go of the arm", "Let go"}},
      {{"get in the car", "get in the back", "get in the back of the car", "get in the vehicle",
        "get in the cruiser", "get in the patrol car", "in the car", "in you go", "watch your head",
        "mind your head", "into the car", "step into the car", "put him in the car", "put her in the car"},
       {"Put in vehicle", "Put in the police car"}},
      {{"get out of the patrol car", "out of the cruiser", "step out of the cruiser", "take him out",
        "take her out"},
       {"Take out of your vehicle"}},
      {{"I'm writing you a ticket", "I'm giving you a ticket", "I'm going to write you a ticket",
        "I'm going to give you a ticket", "I'm writing you a citation", "I'm going to write you a citation",
        "I'm issuing you a citation", "here's your ticket", "here's your citation", "you're getting a ticket",
        "ticket", "citation", "I'm citing you", "sign here", "you're being cited"},
       {"Issue a citation"}},
      {{"I'm taking the cuffs off", "take the cuffs off", "uncuff", "I'm uncuffing you", "let me take those off",
        "cuffs off", "remove the cuffs"},
       {"Uncuff"}},
      {{"tow the vehicle", "tow the car", "this car is getting towed", "your car is being towed",
        "the vehicle is being impounded", "impound the car", "we're towing the car", "call a tow for this car"},
       {"Tow the vehicle"}},
      {{"I have a few questions", "I have some questions", "can I ask you some questions",
        "can I ask you a few questions", "let me ask you some questions", "I need to ask you some questions",
        "answer some questions for me", "mind if I ask you something", "quick question"},
       {"Ask questions"}},
      {{"what are you being charged with", "what are the charges", "show me the charges", "view charges",
        "add a charge", "add charges", "add another charge", "I'm adding a charge", "let's go over the charges"},
       {"Charges"}},
      {{"book him", "book her", "book them", "book the suspect", "you're being booked", "let's get you booked"},
       {"Book suspect"}},
  };
  return k;
}

// Other ways to ask each question (by its text on the questions page).
const std::vector<std::pair<const char*, std::vector<const char*>>>& questionAlts()
{
  static const std::vector<std::pair<const char*, std::vector<const char*>>> k = {
      {"Any weapons in the vehicle?",
       {"any weapons in the car", "are there any weapons in the car", "are there any weapons in the vehicle",
        "do you have any weapons in the car", "any guns in the car", "any guns in the vehicle",
        "is there a gun in the car", "anything dangerous in the car", "any firearms in the vehicle"}},
      {"Anything in the car I should know about?",
       {"anything in the vehicle I should know about", "is there anything in the car", "anything illegal in the car",
        "anything in the car", "any drugs in the car", "are there any drugs in the car",
        "anything I need to know about", "is there anything illegal in the vehicle", "any contraband in the car",
        "anything in here I should know about"}},
      {"Anything on you I should know about? Needles, knives?",
       {"anything on you I should know about", "anything on you", "do you have anything on you",
        "anything sharp on you", "any needles or knives", "any needles", "any knives",
        "anything that's going to stick me", "anything that's going to poke me", "do you have any weapons on you",
        "any weapons on you", "are you carrying anything", "are you carrying", "do you have any drugs on you",
        "anything in your pockets"}},
      {"Anything you want to tell me?",
       {"anything you want to tell me", "is there anything you want to tell me", "anything to say",
        "do you want to tell me anything", "anything you'd like to say", "want to tell me something",
        "is there something you want to say", "do you have anything to say", "do you want to explain"}},
      {"Are you hurt? Do you need a doctor?",
       {"are you hurt", "are you okay", "are you alright", "are you injured", "do you need a doctor",
        "do you need medical", "do you need an ambulance", "do you need medical attention", "are you hurt anywhere",
        "is anybody hurt", "are you bleeding"}},
      {"Did you hit another car back there?",
       {"did you hit another car", "did you hit a car", "did you hit something", "did you hit someone",
        "were you in an accident", "were you in a crash", "did you crash", "did you just hit that car",
        "was that you who hit that car", "did you leave the scene of an accident"}},
      {"Did you know there's a warrant out for you?",
       {"did you know there's a warrant out for you", "did you know you have a warrant",
        "you know you have a warrant", "you have a warrant", "there's a warrant for your arrest",
        "you've got a warrant", "did you know you're wanted"}},
      {"Did you take anything from the store?",
       {"did you take anything", "did you steal anything", "did you steal something", "what did you take",
        "did you take something from the store", "did you shoplift", "did you pay for that",
        "do you have a receipt for that", "what's in the bag", "what's in your bag"}},
      {"Do you have any ID on you?",
       {"do you have ID on you", "got any ID", "you have ID", "you got ID on you", "do you have a license on you",
        "do you have your license", "do you have your wallet", "where's your ID"}},
      {"Do you have any warrants?",
       {"do you have warrants", "any warrants", "are you wanted", "any outstanding warrants",
        "do you have any outstanding warrants", "are there any warrants for you", "you got any warrants"}},
      {"Do you know why I stopped you?",
       {"do you know why I pulled you over", "know why I pulled you over", "know why I stopped you",
        "any idea why I pulled you over", "any idea why I stopped you", "do you know why I'm stopping you",
        "do you know why you're being stopped", "you know why I'm here", "do you know why I'm talking to you",
        "any idea why I'm here"}},
      {"Do you live around here?",
       {"do you live here", "do you live nearby", "you live around here", "where do you live",
        "are you from around here", "are you local", "where are you from", "what's your address"}},
      {"Do you understand your rights?",
       {"do you understand your rights", "do you understand these rights", "do you understand",
        "you have the right to remain silent",
        "you have the right to remain silent anything you say can and will be used against you",
        "do you understand these rights as I have read them to you", "I'm reading you your rights",
        "you have the right to an attorney"}},
      {"Have you been drinking or using anything?",
       {"have you been drinking", "have you been using anything", "are you on anything", "are you high",
        "have you taken anything", "have you been using drugs", "are you under the influence",
        "have you used any drugs today", "are you drunk", "have you smoked anything", "you been smoking"}},
      {"Have you had anything to drink?",
       {"had anything to drink", "have you had any drinks", "have you had a drink", "anything to drink tonight",
        "anything to drink today", "you been drinking", "how many drinks have you had", "when was your last drink",
        "I smell alcohol", "I can smell alcohol", "I smell alcohol on your breath"}},
      {"How fast do you think you were going?",
       {"how fast were you going", "do you know how fast you were going", "do you know your speed",
        "you know how fast you were going", "what's the speed limit here", "do you know the speed limit",
        "you were speeding", "you were going pretty fast", "do you know you were speeding", "were you speeding"}},
      {"How much have you had to drink tonight?",
       {"how much have you had to drink", "how much did you drink", "how many have you had",
        "how much have you been drinking", "how many beers have you had", "how much alcohol have you had"}},
      {"Is there anyone you want us to call?",
       {"is there anyone we can call", "anyone you want us to call", "do you want us to call someone",
        "who can we call for you", "do you want to call anyone", "do you need to call someone",
        "anyone we should contact", "do you want to make a phone call"}},
      {"Is this your vehicle?",
       {"is this your car", "is the car yours", "is this car yours", "do you own this car", "do you own this vehicle",
        "is this car registered to you", "is it your car", "this your car"}},
      {"Mind if I search the vehicle?",
       {"mind if I search the car", "mind if I search your car", "mind if I look in your car",
        "can I search the car", "can I search your car", "can I search your vehicle", "do you consent to a search",
        "do I have your consent to search the car", "mind if I take a look", "can I take a look in the car",
        "is it okay if I search the car", "do you mind if I search your vehicle"}},
      {"Mind if I search you?",
       {"can I search you", "do you mind if I search you", "mind if I pat you down", "can I pat you down",
        "do you consent to a search of your person", "is it okay if I search you", "mind if I check your pockets",
        "can I check your pockets"}},
      {"What are you doing here?",
       {"what are you doing", "what are you doing out here", "what brings you here", "why are you here",
        "what are you doing around here", "what's going on", "what's your business here"}},
      {"What are you up to today?",
       {"what are you up to", "what are you doing today", "what's your plan today", "busy day",
        "how's your day going", "how are you doing today", "how are you today", "what have you been up to"}},
      {"What happened here?",
       {"what happened", "what's going on here", "what's happening", "tell me what happened", "what went on here",
        "can you tell me what happened", "explain what happened", "what's the problem here", "what's the problem"}},
      {"Where are you coming from?",
       {"where have you been", "where were you", "where did you come from", "where you coming from",
        "where are you coming from tonight", "where have you been tonight"}},
      {"Where are you headed?",
       {"where are you going", "where you headed", "where are you heading", "where are you off to",
        "where are you driving to", "where you going in such a hurry", "where to"}},
      {"Where's the gun?",
       {"where is the gun", "where did you put the gun", "where's the weapon", "where is the weapon",
        "what did you do with the gun", "where'd you hide the gun", "where's the knife"}},
      {"Who started this?",
       {"who started it", "who started the fight", "who threw the first punch", "who hit first",
        "whose fault is this", "what started this", "who's responsible"}},
      {"Whose car is this?",
       {"whose vehicle is this", "who owns this car", "who owns this vehicle", "who does this car belong to",
        "who's the owner", "who is the registered owner", "whose car are you driving"}},
      {"Why did you attack that officer?",
       {"why did you attack the officer", "why did you hit the officer", "why did you assault that officer",
        "why did you go after that officer"}},
      {"Why did you fight me?",
       {"why did you hit me", "why did you swing at me", "why did you resist", "why were you resisting",
        "why did you attack me", "why did you assault me"}},
      {"Why did you run?",
       {"why'd you run", "why did you run from me", "why did you flee", "why were you running",
        "why did you take off", "why didn't you stop", "why didn't you pull over", "what were you running from"}},
      {"Why were you driving like that?",
       {"why were you driving so fast", "why were you swerving", "why were you driving so crazy",
        "what was that driving", "why were you weaving", "why did you run that red light", "why did you run the light",
        "why didn't you signal", "you ran a red light", "you were all over the road", "why were you speeding"}},
  };
  return k;
}

// ---- Recogniser thread ----
// group 0: radio, 1: to the person, 2: questions (each a rule of its own, with its openers and closers)
struct Phrase
{
  std::wstring text;
  int id;
  int group;
};
struct Heard
{
  int id = -1; // the command; -2 free speech, -3 something, but no words
  float confidence = 0.f;
  int level = -1; // SAPI's own: -1 low, 0 normal, 1 high
  std::string text;
  ULONGLONG at = 0; // when (GetTickCount64)
  bool second = false; // only on the second look
};

std::mutex g_mx;
std::vector<Phrase> g_grammar;
bool g_grammarNew = false;
std::vector<Heard> g_heard;
std::string g_guess; // what it sounds like so far, while you're still talking
std::atomic<bool> g_listen{false}, g_quit{false};
std::atomic<int> g_state{0}; // 0 starting, 1 ready, -1 not available
HANDLE g_thread = nullptr;
std::atomic<bool> g_running{false};
std::string g_failure;
// Microphones (Windows' speech audio inputs), found by the recogniser thread; the one to use is set before it
// starts (empty: Windows' default). A new choice restarts the thread.
struct Mic
{
  std::wstring id;
  std::string name;
};
std::vector<Mic> g_mics;
std::wstring g_micId;
std::string g_micName = "Windows default";
std::atomic<bool> g_restart{false};
std::atomic<bool> g_retry{false}; // it stopped for want of a microphone: worth trying again
// The last frame the script ran (GetTickCount64). When the game stops running it (paused, suspended) with push to talk
// held, nobody is left to say stop: the recogniser thread closes the microphone by itself.
std::atomic<ULONGLONG> g_beat{0};
constexpr ULONGLONG kStalledMs = 1500, kStaleMs = 2000;

bool stalled()
{
  const ULONGLONG beat = g_beat; // read first: the clock is then never behind it
  return GetTickCount64() - beat > kStalledMs;
}
std::atomic<bool> g_freeSpeech{true}; // free speech too (dictation), matched to the nearest command

std::wstring widen(const std::string& s)
{
  if (s.empty())
    return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
  return w;
}

std::string narrow(const wchar_t* w)
{
  if (!w)
    return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  std::string s(size_t(std::max(0, n - 1)), '\0');
  if (n > 1)
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
  return s;
}

template <typename T> void release(T*& p)
{
  if (p)
    p->Release();
  p = nullptr;
}

// What an event holds (SpClearEvent).
void freeEvent(const SPEVENT& e)
{
  if (e.elParamType == SPET_LPARAM_IS_OBJECT || e.elParamType == SPET_LPARAM_IS_TOKEN)
  {
    if (e.lParam)
      reinterpret_cast<IUnknown*>(e.lParam)->Release();
  }
  else if ((e.elParamType == SPET_LPARAM_IS_POINTER || e.elParamType == SPET_LPARAM_IS_STRING) && e.lParam)
    CoTaskMemFree(reinterpret_cast<void*>(e.lParam));
}

void fail(const char* why, HRESULT hr, bool retry = false)
{
  g_retry = retry;
  std::lock_guard<std::mutex> lock(g_mx);
  g_failure = core::fmt("%s (0x%08lX)", why, (unsigned long)hr);
  g_state = -1;
}

constexpr ULONGLONG kInterest = (1ULL << SPEI_RECOGNITION) | (1ULL << SPEI_FALSE_RECOGNITION) |
                                (1ULL << SPEI_SR_AUDIO_LEVEL) | (1ULL << SPEI_END_SR_STREAM) |
                                (1ULL << SPEI_HYPOTHESIS) |
                                (1ULL << SPEI_RESERVED1) | (1ULL << SPEI_RESERVED2);
std::atomic<int> g_level{0}; // the microphone's level (0..100) while listening
std::atomic<bool> g_twice{false};     // what isn't understood gets a second look
std::atomic<bool> g_noEnglish{false}; // Windows has speech recognition, but not for English

// "409;9": the languages a recogniser is for, as Windows writes them down. English, whichever country's?
bool english(const wchar_t* languages)
{
  for (const wchar_t* p = languages; p && *p;)
  {
    wchar_t* end = nullptr;
    if ((std::wcstoul(p, &end, 16) & 0x3FF) == 0x09)
      return true;
    p = wcschr(p, L';');
    p = p ? p + 1 : nullptr;
  }
  return false;
}

bool english(ISpObjectToken* t)
{
  ISpDataKey* attributes = nullptr;
  wchar_t* languages = nullptr;
  const bool is = SUCCEEDED(t->OpenKey(L"Attributes", &attributes)) && attributes &&
                  SUCCEEDED(attributes->GetStringValue(L"Language", &languages)) && english(languages);
  if (languages)
    CoTaskMemFree(languages);
  release(attributes);
  return is;
}

// The recogniser to use: Windows' default when that's an English one (every phrase here is), else another English one,
// the American first. None: there's none for English on this PC.
ISpObjectToken* englishRecogniser(ISpObjectTokenCategory* cat)
{
  wchar_t* id = nullptr;
  ISpObjectToken* token = nullptr;
  if (SUCCEEDED(cat->GetDefaultTokenId(&id)) &&
      SUCCEEDED(CoCreateInstance(kClsidToken, nullptr, CLSCTX_ALL, kIidToken, reinterpret_cast<void**>(&token))) &&
      (FAILED(token->SetId(nullptr, id, FALSE)) || !english(token)))
    release(token);
  if (id)
    CoTaskMemFree(id);
  IEnumSpObjectTokens* list = nullptr;
  if (!token && SUCCEEDED(cat->EnumTokens(nullptr, L"Language=409", &list)) && list)
  {
    ISpObjectToken* t = nullptr;
    ULONG n = 0;
    while (!token && list->Next(1, &t, &n) == S_OK && n == 1 && t)
    {
      if (english(t))
        token = t;
      else
        t->Release();
      t = nullptr;
    }
  }
  release(list);
  return token;
}

// The three rules of the command list, each: [opener] phrase [closer].
struct CommandList
{
  ISpRecoGrammar* grammar = nullptr;
  SPSTATEHANDLE rules[3] = {};
  std::vector<std::wstring> openers[3], closers[3];

  HRESULT start(ISpRecoContext* ctx)
  {
    const HRESULT hr = ctx->CreateGrammar(1, &grammar);
    if (FAILED(hr))
      return hr;
    const wchar_t* const kRuleNames[3] = {L"radio", L"person", L"questions"};
    for (int g = 0; g < 3; ++g)
    {
      grammar->GetRule(kRuleNames[g], DWORD(g + 1), SPRAF_TopLevel | SPRAF_Active | SPRAF_Dynamic, TRUE, &rules[g]);
      for (const char* o : g ? kPersonOpeners : kRadioOpeners)
        openers[g].push_back(widen(o));
      for (const char* c : g ? kPersonClosers : kRadioClosers)
        closers[g].push_back(widen(c));
    }
    return hr;
  }

  // Not listening afterwards: the rules are to be switched on again.
  HRESULT fill(const std::vector<Phrase>& phrases)
  {
    grammar->SetRuleState(nullptr, nullptr, SPRS_INACTIVE);
    for (int g = 0; g < 3; ++g)
    {
      grammar->ClearRule(rules[g]);
      // start -> [opener] -> phrase (carries the command) -> [closer] -> end
      SPSTATEHANDLE afterOpener = nullptr, afterPhrase = nullptr;
      grammar->CreateNewState(rules[g], &afterOpener);
      grammar->CreateNewState(rules[g], &afterPhrase);
      grammar->AddWordTransition(rules[g], afterOpener, nullptr, nullptr, SPWT_LEXICAL, 1.0f, nullptr);
      for (const std::wstring& o : openers[g])
        grammar->AddWordTransition(rules[g], afterOpener, o.c_str(), L" ", SPWT_LEXICAL, 0.5f, nullptr);
      int added = 0;
      for (const Phrase& p : phrases)
        if (p.group == g)
        {
          SPPROPERTYINFO prop = {};
          prop.pszName = L"id";
          prop.ulId = 1;
          prop.vValue.vt = VT_I4;
          prop.vValue.lVal = p.id;
          if (SUCCEEDED(grammar->AddWordTransition(afterOpener, afterPhrase, p.text.c_str(), L" ", SPWT_LEXICAL, 1.0f, &prop)))
            ++added;
        }
      if (!added)
      {
        // An empty rule won't commit: a word nobody says, heard as nothing.
        SPPROPERTYINFO prop = {};
        prop.pszName = L"id";
        prop.ulId = 1;
        prop.vValue.vt = VT_I4;
        prop.vValue.lVal = -1;
        grammar->AddWordTransition(afterOpener, afterPhrase, L"xylophone zeppelin quasar", L" ", SPWT_LEXICAL, 0.01f, &prop);
      }
      grammar->AddWordTransition(afterPhrase, nullptr, nullptr, nullptr, SPWT_LEXICAL, 1.0f, nullptr);
      for (const std::wstring& c : closers[g])
        grammar->AddWordTransition(afterPhrase, nullptr, c.c_str(), L" ", SPWT_LEXICAL, 0.5f, nullptr);
    }
    return grammar->Commit(0);
  }
};

// The command in a result of the list, with the words. FALSE: none.
bool commandIn(ISpRecoResult* r, Heard* h)
{
  SPPHRASE* ph = nullptr;
  if (FAILED(r->GetPhrase(&ph)) || !ph)
    return false;
  h->id = ph->ullGrammarID == 2 ? -2 : ph->pProperties ? int(ph->pProperties->vValue.lVal) : -1;
  h->confidence = ph->Rule.SREngineConfidence;
  h->level = ph->Rule.Confidence;
  h->at = GetTickCount64();
  if (h->id == -2)
  {
    // Dictation has no phrase of ours behind it: how sure it is of its words, on average. 1 when it doesn't say.
    float sum = 0.f;
    const ULONG n = ph->pElements ? ph->Rule.ulCountOfElements : 0;
    for (ULONG i = 0; i < n; ++i)
      sum += ph->pElements[i].SREngineConfidence;
    if (sum > 0.f)
      h->confidence = sum / float(n);
    else if (h->confidence <= 0.f)
      h->confidence = 1.f;
  }
  wchar_t* text = nullptr;
  if (SUCCEEDED(r->GetText(SP_GETWHOLEPHRASE, SP_GETWHOLEPHRASE, TRUE, &text, nullptr)) && text)
  {
    h->text = narrow(text);
    CoTaskMemFree(text);
  }
  CoTaskMemFree(ph);
  return true;
}

int wordCount(const std::string& text)
{
  int n = 0;
  for (size_t i = 0; i < text.size(); ++i)
    n += text[i] != ' ' && (i == 0 || text[i - 1] == ' ') ? 1 : 0;
  return n;
}

// The recogniser drops whatever it isn't 0.6 sure of, and a short "code four" often gets no more than 0.5. Most talk that
// isn't on the list stays under 0.36 there, so from this on it's believed, when it's something that's easily put right.
constexpr float kSure = 0.4f;
// What can't be taken back, calls everybody out or sends them all away still has to be as sure as the recogniser wants it:
// "when you're done we can leave" was "you're done" at 0.51, "you're good at this" was "you're good" at 0.45, "he's got a
// new car" was "he's got a gun" at 0.44. The words "code four" themselves: no small talk came nearer to them than 0.40.
constexpr float kSureCostly = 0.6f, kSureCode4 = 0.45f;

float sureEnough(const Heard& h)
{
  switch (h.id)
  {
  case kCode4:
    return h.text.find("code four") != std::string::npos ? kSureCode4 : kSureCostly;
  case kShots:
  case kCancel:
  case kDecline:
    return kSureCostly;
  default:
    break;
  }
  if (h.id >= kPersonBase && size_t(h.id - kPersonBase) < personCmds().size())
    for (const char* costly : {"Arrest", "Uncuff", "Release", "Let go with a warning", "Let go of the arm", "Book suspect"})
      if (personCmds()[size_t(h.id - kPersonBase)].labels.front() == costly)
        return kSureCostly;
  return kSure;
}

// The second look. Free speech listens next to the command list, and it takes commands away from it: "code four" was
// written down as "coach for", or the two left each other so unsure that nothing came out at all. So when no command was
// heard, the same sound, as it was recorded from the microphone, goes through the list alone: a recogniser of its own on
// this same thread, which never has a microphone, only that recording. It takes a few hundredths of a second.
struct SecondLook
{
  static constexpr double kShortest = 0.25, kLongest = 9.0; // s of sound: a cough, or a story: no command either way
  static constexpr ULONGLONG kPatience = 1200;              // ms
  static constexpr ULONGLONG kEvents = (1ULL << SPEI_RECOGNITION) | (1ULL << SPEI_FALSE_RECOGNITION) | (1ULL << SPEI_END_SR_STREAM) |
                                       (1ULL << SPEI_RESERVED1) | (1ULL << SPEI_RESERVED2);

  ISpRecognizer* reco = nullptr;
  ISpRecoContext* ctx = nullptr;
  CommandList list;
  bool filled = false; // with the phrases as they are now

  bool start(ISpObjectToken* engine)
  {
    if (SUCCEEDED(CoCreateInstance(kClsidInprocReco, nullptr, CLSCTX_ALL, kIidRecognizer, reinterpret_cast<void**>(&reco))) &&
        SUCCEEDED(reco->SetRecognizer(engine)) && SUCCEEDED(reco->SetRecoState(SPRST_INACTIVE)) &&
        SUCCEEDED(reco->CreateRecoContext(&ctx)) && SUCCEEDED(ctx->SetNotifyWin32Event()) &&
        SUCCEEDED(ctx->SetInterest(kEvents, kEvents)) &&
        SUCCEEDED(list.start(ctx)))
    {
      reco->SetPropertyNum(L"AdaptationOn", 0); // (it learns your voice from the microphone, not from everything twice)
      return true;
    }
    stop();
    return false;
  }

  void stop()
  {
    release(list.grammar), release(ctx), release(reco);
  }

  // FOUND: what the first listening made of it, replaced by the command when there is one (TRUE).
  bool look(ISpRecoResult* first, const std::vector<Phrase>& phrases, Heard* found)
  {
    SPRECORESULTTIMES times = {};
    if (!reco || phrases.empty() || FAILED(first->GetResultTimes(&times)))
      return false;
    const double seconds = double(times.ullLength) / 1e7;
    ISpStreamFormat* sound = nullptr;
    if (seconds < kShortest || seconds > kLongest || FAILED(first->GetAudio(0, 0, &sound)) || !sound)
      return false;
    if (!filled && FAILED(list.fill(phrases)))
    {
      sound->Release();
      return false;
    }
    filled = true;
    Heard command;
    bool got = false, over = FAILED(reco->SetInput(sound, TRUE)) || FAILED(list.grammar->SetRuleState(nullptr, nullptr, SPRS_ACTIVE)) ||
                             FAILED(reco->SetRecoState(SPRST_ACTIVE));
    const ULONGLONG from = GetTickCount64();
    while (!over && !g_quit && GetTickCount64() - from < kPatience)
    {
      WaitForSingleObject(ctx->GetNotifyEventHandle(), 20);
      over = events(&got, &command);
    }
    reco->SetRecoState(SPRST_INACTIVE_WITH_PURGE);
    list.grammar->SetRuleState(nullptr, nullptr, SPRS_INACTIVE);
    bool late = true;
    Heard rest;
    events(&late, &rest); // (what is still in the queue belongs to this sound, not to the next)
    sound->Release();
    // A long sentence that free speech wrote down isn't a command of two words.
    if (!got || (found->id == -2 && wordCount(found->text) > 2 * wordCount(command.text) + 2))
      return false;
    *found = command;
    return true;
  }

private:
  // TRUE: the recording is through. The first command in it counts, if it's sure enough of it.
  bool events(bool* got, Heard* found)
  {
    bool over = false;
    SPEVENT e;
    ULONG n = 0;
    while (SUCCEEDED(ctx->GetEvents(1, &e, &n)) && n == 1)
    {
      if (e.eEventId == SPEI_END_SR_STREAM)
        over = true;
      else if ((e.eEventId == SPEI_RECOGNITION || e.eEventId == SPEI_FALSE_RECOGNITION) && e.elParamType == SPET_LPARAM_IS_OBJECT &&
               e.lParam && !*got)
      {
        Heard h;
        if (commandIn(reinterpret_cast<ISpRecoResult*>(e.lParam), &h) && h.id >= 0 && h.confidence >= sureEnough(h))
        {
          *found = h;
          *got = over = true;
        }
      }
      freeEvent(e);
    }
    return over;
  }
};

void recogniser()
{
  const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ISpRecognizer* reco = nullptr;
  ISpObjectTokenCategory* cat = nullptr;
  ISpObjectToken* token = nullptr;
  IUnknown* audio = nullptr;
  ISpRecoContext* ctx = nullptr;
  CommandList commands;
  g_noEnglish = false;
  HRESULT hr = CoCreateInstance(kClsidInprocReco, nullptr, CLSCTX_ALL, kIidRecognizer, reinterpret_cast<void**>(&reco));
  if (FAILED(hr))
    return fail("no speech recogniser", hr), CoUninitialize();
  // An English recogniser (Windows' desktop speech recognition) and the default microphone. One for another language
  // would load the list and never hear a word of it.
  if (SUCCEEDED(CoCreateInstance(kClsidTokenCategory, nullptr, CLSCTX_ALL, kIidTokenCategory,
                                 reinterpret_cast<void**>(&cat))) &&
      SUCCEEDED(cat->SetId(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Recognizers", FALSE)))
  {
    token = englishRecogniser(cat);
    if (!token)
    {
      g_noEnglish = true;
      fail("Windows has no speech recogniser for English", S_FALSE);
      release(cat), release(reco);
      CoUninitialize();
      return;
    }
    reco->SetRecognizer(token);
  }
  // The microphones Windows offers speech recognition, and the one you picked (if it's still there).
  std::wstring want;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    want = g_micId;
  }
  std::vector<Mic> mics;
  ISpObjectTokenCategory* audioCat = nullptr;
  ISpObjectToken* micToken = nullptr;
  std::string micName = "Windows default";
  if (SUCCEEDED(CoCreateInstance(kClsidTokenCategory, nullptr, CLSCTX_ALL, kIidTokenCategory,
                                 reinterpret_cast<void**>(&audioCat))) &&
      SUCCEEDED(audioCat->SetId(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\AudioInput", FALSE)))
  {
    IEnumSpObjectTokens* list = nullptr;
    if (SUCCEEDED(audioCat->EnumTokens(nullptr, nullptr, &list)) && list)
    {
      ISpObjectToken* t = nullptr;
      ULONG n = 0;
      while (list->Next(1, &t, &n) == S_OK && n == 1 && t)
      {
        wchar_t* tid = nullptr;
        wchar_t* desc = nullptr;
        t->GetId(&tid);
        t->GetStringValue(nullptr, &desc);
        Mic m{tid ? tid : L"", desc ? narrow(desc) : "Microphone"};
        if (!want.empty() && m.id == want && !micToken)
        {
          micToken = t;
          micToken->AddRef();
          micName = m.name;
        }
        mics.push_back(m);
        if (tid)
          CoTaskMemFree(tid);
        if (desc)
          CoTaskMemFree(desc);
        t->Release();
        t = nullptr;
      }
      list->Release();
    }
  }
  {
    std::lock_guard<std::mutex> lock(g_mx);
    g_mics = mics;
    g_micName = micName;
  }
  if (micToken)
    hr = reco->SetInput(micToken, TRUE);
  else
  {
    hr = CoCreateInstance(kClsidAudioIn, nullptr, CLSCTX_ALL, kIidUnknown, reinterpret_cast<void**>(&audio));
    if (SUCCEEDED(hr))
      hr = reco->SetInput(audio, TRUE);
  }
  if (FAILED(hr))
  {
    fail("no microphone", hr, true);
    release(audio), release(micToken), release(audioCat), release(token), release(cat), release(reco);
    CoUninitialize();
    return;
  }
  reco->SetRecoState(SPRST_INACTIVE);
  if (FAILED(hr = reco->CreateRecoContext(&ctx)) || FAILED(hr = ctx->SetNotifyWin32Event()) ||
      FAILED(hr = ctx->SetInterest(kInterest, kInterest)) || FAILED(hr = commands.start(ctx)))
  {
    fail("the recogniser wouldn't start", hr);
    release(commands.grammar), release(ctx), release(audio), release(micToken), release(audioCat), release(token), release(cat),
        release(reco);
    CoUninitialize();
    return;
  }
  // Free speech: Windows' dictation alongside the command list. What it writes down is matched to the nearest
  // command on the script thread, so a wording that isn't on the list still works.
  ISpRecoGrammar* dictation = nullptr;
  if (g_freeSpeech && SUCCEEDED(ctx->CreateGrammar(2, &dictation)) && FAILED(dictation->LoadDictation(nullptr, SPLO_STATIC)))
    release(dictation);
  // What free speech takes from the list is looked at a second time (the sound of each result is kept for that).
  SecondLook again;
  const bool twice = dictation && token && SUCCEEDED(ctx->SetAudioOptions(SPAO_RETAIN_AUDIO, nullptr, nullptr)) && again.start(token);
  g_twice = twice;
  std::vector<Phrase> phrases; // the list as it is
  g_state = 1;
  const HANDLE ev = ctx->GetNotifyEventHandle();
  bool listening = false;
  bool cut = false;       // the microphone was closed on you (game stalled or not in front): what it heard is dropped
  HRESULT lost = S_OK;    // the microphone went away
  while (!g_quit && SUCCEEDED(lost))
  {
    bool rebuild = false;
    {
      std::lock_guard<std::mutex> lock(g_mx);
      if (g_grammarNew)
      {
        phrases.swap(g_grammar);
        g_grammarNew = false;
        rebuild = true;
      }
    }
    if (rebuild)
    {
      again.filled = false; // (filled when it's needed)
      const HRESULT committed = commands.fill(phrases);
      if (FAILED(committed))
      {
        std::lock_guard<std::mutex> lock(g_mx);
        g_failure = core::fmt("the phrase list wouldn't load (0x%08lX)", (unsigned long)committed);
      }
      listening = false; // re-armed below
    }
    const bool asked = g_listen;
    const bool want = asked && !stalled() && game::gameFocused();
    if (asked && !want)
      cut = true;
    else if (want)
      cut = false;
    if (want != listening)
    {
      listening = want;
      commands.grammar->SetRuleState(nullptr, nullptr, want ? SPRS_ACTIVE : SPRS_INACTIVE);
      if (dictation)
        dictation->SetDictationState(want ? SPRS_ACTIVE : SPRS_INACTIVE);
      const HRESULT set = reco->SetRecoState(want ? SPRST_ACTIVE : SPRST_INACTIVE);
      if (want && FAILED(set))
        lost = set;
    }
    WaitForSingleObject(ev, 40);
    SPEVENT e;
    ULONG got = 0;
    while (SUCCEEDED(ctx->GetEvents(1, &e, &got)) && got == 1)
    {
      if (e.eEventId == SPEI_END_SR_STREAM)
      {
        if (listening && FAILED(HRESULT(e.lParam)))
          lost = HRESULT(e.lParam); // unplugged while listening
      }
      else if (e.eEventId == SPEI_RECOGNITION && e.elParamType == SPET_LPARAM_IS_OBJECT && e.lParam && !cut)
      {
        ISpRecoResult* r = reinterpret_cast<ISpRecoResult*>(e.lParam);
        Heard h;
        if (commandIn(r, &h))
        {
          if (twice && (h.id < 0 || h.level < 0))
            h.second = again.look(r, phrases, &h);
          std::lock_guard<std::mutex> lock(g_mx);
          g_heard.push_back(h);
        }
      }
      else if (e.eEventId == SPEI_HYPOTHESIS && e.elParamType == SPET_LPARAM_IS_OBJECT && e.lParam && !cut)
      {
        wchar_t* text = nullptr;
        if (SUCCEEDED(reinterpret_cast<ISpRecoResult*>(e.lParam)
                          ->GetText(SP_GETWHOLEPHRASE, SP_GETWHOLEPHRASE, TRUE, &text, nullptr)) &&
            text)
        {
          std::lock_guard<std::mutex> lock(g_mx);
          g_guess = narrow(text);
          CoTaskMemFree(text);
        }
      }
      else if (e.eEventId == SPEI_SR_AUDIO_LEVEL)
        g_level = int(e.wParam);
      else if (e.eEventId == SPEI_FALSE_RECOGNITION && !cut)
      {
        Heard h;
        ISpRecoResult* r = e.elParamType == SPET_LPARAM_IS_OBJECT ? reinterpret_cast<ISpRecoResult*>(e.lParam) : nullptr;
        if (!r || !commandIn(r, &h) || h.id < 0 || h.confidence < sureEnough(h))
        {
          h = Heard();
          h.id = -3;
          if (twice && r)
            h.second = again.look(r, phrases, &h);
        }
        h.at = GetTickCount64();
        std::lock_guard<std::mutex> lock(g_mx);
        g_heard.push_back(h);
      }
      freeEvent(e);
    }
  }
  if (FAILED(lost))
    fail("the microphone stopped working", lost, true);
  reco->SetRecoState(SPRST_INACTIVE);
  again.stop();
  release(dictation), release(commands.grammar), release(ctx), release(audio), release(micToken), release(audioCat), release(token),
      release(cat), release(reco);
  if (SUCCEEDED(co))
    CoUninitialize();
}

// ---- Script thread ----
bool g_loaded = false, g_enabled = true;
int g_key = 'K';
WORD g_padButton = 0x0080; // right stick click (R3)
float g_minConfidence = 0.3f;
bool g_held = false;
double g_stopAt = 0;
bool g_reportedState = false;
bool g_logSpeech = false;     // voice_log_speech
bool g_toldOff = false;       // the player was told why holding the button does nothing
double g_retryAt = 0;         // when to look for a microphone again
bool g_quickRetry = true;     // the first time soon (it was only just unplugged), then every half minute
std::string g_loggedFailure;  // so trying again doesn't write the same line each time
Ped g_talkingTo;
bool g_toRadio = false; // with someone in front of you: what you're saying is for dispatch
bool facingSomeone()
{
  return game::exists(g_talkingTo) && !game::dead(g_talkingTo);
}
Ped g_loudTo; // not near enough to talk to, but they hear your car's loudspeaker
bool g_loudMoving = false;
std::vector<std::string> g_questions;
// The phrase list as built (for matching free speech), who it was built for, and when to look again.
struct Known
{
  std::vector<std::string> words;
  int id;
  std::string text;
};
std::vector<Known> g_known;
Ped g_builtFor, g_builtLoud;
std::string g_builtDog; // your K9 partner's name in the list (empty: it isn't with you)
bool g_builtMoving = false;
bool g_built = false;
double g_nextBuild = 0;

using PadFn = BOOL (*)(VhPad*);
PadFn padFn()
{
  static PadFn fn = reinterpret_cast<PadFn>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "getPadState"));
  return fn;
}

WORD padBit(const std::string& name)
{
  static const std::pair<const char*, WORD> k[] = {
      {"NONE", 0},       {"DPAD_UP", 0x0001}, {"DPAD_DOWN", 0x0002}, {"DPAD_LEFT", 0x0004}, {"DPAD_RIGHT", 0x0008},
      {"MENU", 0x0010},  {"VIEW", 0x0020},    {"LS", 0x0040},        {"RS", 0x0080},        {"LB", 0x0100},
      {"RB", 0x0200},    {"A", 0x1000},       {"B", 0x2000},         {"X", 0x4000},         {"Y", 0x8000}};
  std::string n = name;
  for (char& c : n)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  for (const auto& b : k)
    if (n == b.first)
      return b.second;
  return 0x0080;
}

void loadSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = ini.geti("voice", 1) != 0;
  const std::string key = ini.get("voice_key", "K");
  g_key = key.size() == 1 ? std::toupper(static_cast<unsigned char>(key[0])) : 'K';
  g_padButton = padBit(ini.get("voice_pad", "RS"));
  g_minConfidence = float(std::atof(ini.get("voice_min_confidence", "0.3").c_str()));
  g_freeSpeech = ini.geti("voice_free_speech", 1) != 0;
  g_logSpeech = ini.geti("voice_log_speech", 0) != 0;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    g_micId = widen(ini.get("voice_mic", ""));
  }
  g_loaded = true;
}

// ViceHook passes no keys on while its console is open: a K typed there isn't push to talk. So the press itself has to
// have come through ViceHook, not only the key be down.
std::atomic<bool> g_keyCame{false};
bool g_keysAsked = false;

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL, BOOL isUp)
{
  if (int(key) == g_key)
    g_keyCame = !isUp;
}

bool pttHeld()
{
  if (!g_keysAsked)
  {
    g_keysAsked = true;
    keyboardHandlerRegister(onKey);
  }
  bool held = g_key && game::gameFocused() && game::keyDown(g_key);
  if (!held)
    g_keyCame = false; // its release may have gone to the console
  held = held && g_keyCame && !input::typing();
  // The pad button, unless it's VODKA turning a key you hold into pad buttons (that kept push to talk on while you
  // ran or crouched on the keyboard).
  if (!held && g_padButton && game::gameFocused() && padFn() && !input::keyboardEcho())
  {
    VhPad pad = {};
    if (padFn()(&pad) && (pad.buttons & g_padButton))
      held = true;
  }
  held = held && !ui::menuUp() && !input::screenTaken();
  // Held for 20 s straight: taken for stuck, ignored until it's let go.
  static double s_since = 0;
  static bool s_stuck = false;
  const double now = core::now();
  if (!held)
  {
    s_since = 0;
    s_stuck = false;
    return false;
  }
  if (s_since == 0)
    s_since = now;
  if (!s_stuck && now - s_since > 20.0)
  {
    s_stuck = true;
    core::log("voice: push to talk held for 20 s: taken for stuck, ignored until released");
  }
  return !s_stuck;
}

// The phrases for this press: radio always, and the person you face with their questions.
// A phrase as the recogniser takes it: lower case, no punctuation (a question's "?", the comma in "License and
// registration, please.").
std::string spoken(const std::string& text)
{
  std::string out;
  for (char c : text)
  {
    if (c == '?' || c == '.' || c == '!' || c == ',')
      c = ' ';
    if (c == ' ' && (out.empty() || out.back() == ' '))
      continue;
    out += char(std::tolower(static_cast<unsigned char>(c)));
  }
  while (!out.empty() && out.back() == ' ')
    out.pop_back();
  return out;
}

// Words that don't tell commands apart (fillers, openers, closers).
bool filler(const std::string& w)
{
  static const char* const k[] = {"the", "a", "an", "to", "me", "please", "uh", "um", "okay", "ok", "hey", "sir",
                                  "maam", "dispatch", "control", "over", "now", "right", "can", "could", "you",
                                  "i", "need", "get", "go", "and", "so", "just", "some", "yo", "buddy", "man", "for",
                                  "would", "will", "be", "is", "are", "of", "my", "your"};
  for (const char* f : k)
    if (w == f)
      return true;
  return false;
}

std::vector<std::string> keyWords(const std::string& text)
{
  std::vector<std::string> out;
  std::string w;
  auto flush = [&] {
    if (!w.empty() && !filler(w) && std::find(out.begin(), out.end(), w) == out.end())
      out.push_back(w);
    w.clear();
  };
  for (char c : spoken(text))
  {
    if (c == ' ')
      flush();
    else if (c != '\'' && c != '-')
      w += c;
  }
  flush();
  return out;
}

// "Road block", as free speech writes it, is a roadblock; "block the road" is traffic.
std::string asSaid(const std::string& text)
{
  std::string t = " " + spoken(text) + " ";
  for (const auto& w : {std::make_pair(" road block ", " roadblock "), std::make_pair(" k 9 ", " k nine "),
                        std::make_pair(" k9 ", " k nine "), std::make_pair(" k-9 ", " k nine "), std::make_pair(" code 4 ", " code four "),
                        std::make_pair(" code 3 ", " code three "), std::make_pair(" code 2 ", " code two ")})
    for (size_t at; (at = t.find(w.first)) != std::string::npos;)
      t.replace(at, strlen(w.first), w.second);
  return t;
}

// Free speech matched to the phrase list: the phrase sharing the most of its key words with what was said.
// -1 when nothing comes close.
// Said to the radio: it starts with a radio word ("dispatch", "control", a ten-code...) or asks for what only
// dispatch gives (backup, units, SWAT, EMS, a tow, transport, air support). With people around, that still goes
// to dispatch, not to them.
bool radioIntent(const std::string& said)
{
  const std::string t = asSaid(said);
  for (const char* k : {" dispatch ", " hey dispatch ", " okay dispatch ", " control ", " central ", " radio ", " ten ", " all units "})
    if (t.find(k) != std::string::npos && t.find(k) < 4)
      return true;
  // "Show me ten six" is for dispatch, "show me your hands" for the one in front of you: the next word tells.
  const size_t show = t.find(" show me ");
  if (show < 4 && show + 9 < t.size())
  {
    const std::string next = t.substr(show + 9);
    if (next.rfind("your ", 0) != 0 && next.rfind("some ", 0) != 0 && next.rfind("the ", 0) != 0)
      return true;
  }
  for (const char* k : {" backup ", " back up ", " units ", " unit ", " swat ", " ems ", " ambulance ", " medic ",
                        " tow ", " wrecker ", " transport ", " air support ", " helicopter ", " chopper ", " code three ",
                        " code four ", " code 3 ", " code 4 ", " shots fired ", " officer down ", " ten four ", " radar ",
                        " spikes ", " spike strip ", " stop sticks ", " roadblock ", " to pit ", " pit maneuver ", " pit authorization ",
                        " k nine unit ", " canine unit "})
    if (t.find(k) != std::string::npos)
      return true;
  return false;
}

int nearest(const std::string& said, std::string* phrase, float* score)
{
  const std::string whole = asSaid(said);
  const std::vector<std::string> a = keyWords(whole);
  if (a.empty())
    return -1;
  // "We are code four here": those two words say it all, in whatever short sentence. ("We're not code four" isn't one.)
  if (whole.find(" code four ") != std::string::npos && wordCount(whole) <= 6)
  {
    if (whole.find(" not ") != std::string::npos)
      return -1;
    *phrase = "code four";
    *score = 1.f;
    return kCode4;
  }
  const bool radioOnly = radioIntent(said);
  int best = -1;
  float bestScore = 0.f;
  for (const Known& k : g_known)
  {
    if (k.words.empty() || (radioOnly && k.id >= kRadioCount))
      continue;
    // One telling word isn't enough ("in" isn't "in you go", "down" isn't "get down"): the whole phrase was said.
    if (k.words.size() == 1 && whole.find(" " + k.text + " ") == std::string::npos)
      continue;
    int common = 0;
    for (const std::string& w : k.words)
      common += std::find(a.begin(), a.end(), w) != a.end() ? 1 : 0;
    const float s = float(common) / float(std::max(a.size(), k.words.size()));
    if (s > bestScore)
      bestScore = s, best = k.id, *phrase = k.text;
  }
  *score = bestScore;
  return bestScore >= 0.6f ? best : -1;
}

void buildGrammar(bool log = true)
{
  std::vector<Phrase> list;
  std::vector<std::string> seen; // a phrase goes to the first command that has it
  std::vector<Known> known;
  auto add = [&](const std::string& text, int id, int group) {
    const std::string k = spoken(text);
    if (k.empty() || std::find(seen.begin(), seen.end(), k) != seen.end())
      return;
    seen.push_back(k);
    list.push_back({widen(k), id, group});
    known.push_back({keyWords(k), id, k});
  };
  g_talkingTo = contacts::voiceTarget();
  g_loudTo = contacts::loudspeakerTarget(&g_loudMoving);
  g_questions.clear();
  if (game::exists(g_talkingTo))
  {
    // To the person first: "run the plate" said to a driver runs theirs.
    for (size_t i = 0; i < personCmds().size(); ++i)
      for (const char* p : personCmds()[i].phrases)
        add(p, int(kPersonBase + i), 1);
    g_questions = contacts::voiceQuestions(g_talkingTo);
    for (size_t i = 0; i < g_questions.size(); ++i)
    {
      add(g_questions[i], int(kQuestionBase + i), 2);
      for (const auto& qa : questionAlts())
        if (g_questions[i] == qa.first)
          for (const char* alt : qa.second)
            add(alt, int(kQuestionBase + i), 2);
    }
  }
  // Over the loudspeaker: only where to stop.
  else if (game::exists(g_loudTo))
    for (size_t i = 0; i < personCmds().size(); ++i)
    {
      const auto& labels = personCmds()[i].labels;
      auto does = [&](const char* l) { return std::find(labels.begin(), labels.end(), std::string(l)) != labels.end(); };
      if (g_loudMoving ? does("Stop right there") : (does("Move to a safer place") || does("Pull a little further ahead") || does("Copy my car")))
        for (const char* p : personCmds()[i].phrases)
          add(p, int(kPersonBase + i), 1);
    }
  g_builtDog = k9partner::present() ? k9partner::name() : std::string();
  if (!g_builtDog.empty())
    for (const RadioCmd& c : dogCmds())
      for (const char* p : c.phrases)
      {
        add(g_builtDog + " " + p, int(c.id), 0);
        add(p, int(c.id), 0);
      }
  for (const RadioCmd& c : radioCmds())
    for (const char* p : c.phrases)
      add(p, int(c.id), 0);
  if (log)
    core::log("voice: listening for %d phrases%s", int(list.size()),
              game::exists(g_talkingTo) ? core::fmt(" (talking to %s)", persona::name(g_talkingTo).c_str()).c_str() : "");
  g_known.swap(known);
  g_builtFor = g_talkingTo;
  g_builtLoud = g_loudTo;
  g_builtMoving = g_loudMoving;
  g_built = true;
  std::lock_guard<std::mutex> lock(g_mx);
  g_grammar.swap(list);
  g_grammarNew = true;
}

// The list no longer fits who you're facing: someone else, or other questions for the same person (they were stopped or
// arrested since).
bool listStale(const Ped& t)
{
  bool moving = false;
  const Ped loud = contacts::loudspeakerTarget(&moving);
  if (!(loud == g_builtLoud) || (loud.valid() && moving != g_builtMoving))
    return true;
  if ((k9partner::present() ? k9partner::name() : std::string()) != g_builtDog)
    return true;
  return !g_built || !(t == g_builtFor) || contacts::voiceQuestions(t) != g_questions;
}

// A row of the chase's menu by its name: the first of LABELS it has now.
bool tacticsRow(std::initializer_list<const char*> labels)
{
  ui::Items items;
  tactics::addRows(items);
  for (const char* want : labels)
    for (const ui::Item& it : items)
      if (!it.header && it.select && it.label == want)
      {
        it.select();
        return true;
      }
  return false;
}

// A line of that menu that only tells you something ("PIT authorized").
bool tacticsAllowed(const char* label)
{
  ui::Items items;
  tactics::addRows(items);
  return std::any_of(items.begin(), items.end(), [&](const ui::Item& it) { return it.label == label; });
}

const std::vector<std::string> kPlateRow = {"Run the plate", "Run the registration"};
const std::vector<std::string> kNameRow = {"Ask for ID", "Ask for identification"};

// SAID: your words, where they make a difference.
void runRadio(int id, const std::string& said)
{
  using backup::Type;
  const std::string words = asSaid(said);
  switch (Cmd(id))
  {
  case kBackup3: backup::request(Type::Patrol3); break;
  case kBackup2: backup::request(Type::Patrol2); break;
  case kSwat:
    if (!career::refused(careerrules::Kit::Swat))
      backup::request(Type::Swat);
    break;
  case kAir:
    if (!career::refused(careerrules::Kit::Air))
      backup::request(Type::Air);
    break;
  case kEms: backup::request(Type::Ems); break;
  case kTransport:
    if (contacts::custodyCount() == 0)
      core::notify("Dispatch: you have no one in custody to transport.");
    else
      transport::request();
    break;
  case kTow: tow::requestLooking(); break;
  case kShots: scene::shotsFired(); break;
  case kLookScene: cases::searchScene(); break;
  case kBagIt: evidencescene::bag(); break;
  case kLightOut: evidencescene::light(true); break;
  case kLightAway: evidencescene::light(false); break;
  case kCallBack: cases::callBack(); break;
  case kNotes: cases::openNotes(); break;
  case kBusy: callouts::setBusy(true); break;
  case kAvailable: callouts::setBusy(false); break;
  case kCode4:
  {
    // "Code four" itself ends the call you're on, when nobody on it is left. "Units can clear" only sends the units.
    const bool closed = words.find(" code four ") != std::string::npos && callouts::codeFour();
    const radio::Answered once(closed); // dispatch has said "code four, back in service"
    const int air = codefour::sign() ? 1 : 0; // four fingers up: Air One goes by itself after that
    if (backup::count() + backup::emsCount() > air) // an ambulance alone too
      backup::dismiss();
    else if (air == 0)
      radio::say(core::fmt("Copy %s, code four.", radio::callsignSpoken().c_str()), true);
    break;
  }
  case kCancel:
    if (backup::count() + backup::emsCount() > 0)
      backup::dismiss();
    else if (tow::canCancel())
      tow::cancel();
    else if (transport::canCancel())
      transport::cancel();
    else
      radio::say(core::fmt("Copy %s, disregard.", radio::callsignSpoken().c_str()), true);
    break;
  case kDecline:
    if (callouts::pending())
      callouts::decline();
    else
      core::notify("Dispatch: no call waiting for you.");
    break;
  case kOnScene:
    radio::say(core::fmt("Copy %s, show you on scene.", radio::callsignSpoken().c_str()), true);
    break;
  case kAck:
    radio::say("Ten four.", true);
    break;
  case kRadar:
    radar::toggle();
    break;
  case kRadarOn:
  case kRadarOff:
    if (radar::on() != (Cmd(id) == kRadarOn))
      radar::toggle();
    else
      core::notify(radar::on() ? "The radar is already on." : "The radar is already off.");
    break;
  case kRadarLock:
    radar::lock();
    break;
  case kTrafficStop:
  {
    const Ped target = contacts::interactionTarget();
    if (game::exists(target) && game::inVehicle(target) && !contacts::isStopped(target) && !contacts::inCustody(target) &&
        !pursuit::involves(target)) // (as the Traffic key: a call's suspect too)
      contacts::stop(target); // dispatch answers from there (and not when the driver takes off instead)
    else
      core::notify("No car in front of you to pull over.");
    break;
  }
  case kRunPlate:
  {
    // Of the one you're talking to, else of the car in front of you.
    const Ped who = contacts::voiceTarget(), ahead = contacts::interactionTarget();
    if ((!game::exists(who) || !contacts::voiceAction(who, kPlateRow)) &&
        (!game::exists(ahead) || !game::inVehicle(ahead) || !contacts::voiceAction(ahead, kPlateRow)))
      core::notify("Dispatch: no plate to run. Get behind a car or stand by one first.");
    break;
  }
  case kRunName:
  {
    const Ped who = contacts::voiceTarget();
    if (!game::exists(who) || !contacts::voiceAction(who, kNameRow))
      core::notify("Dispatch: no one to run. Face the person first.");
    break;
  }
  case kRespond:
    if (callouts::pending())
      callouts::accept();
    else
      core::notify("Dispatch: no call waiting for you.");
    break;
  case kPursuitUnits: pursuit::requestUnits(); break;
  // As the rows of the chase's menu do it (where there's none, what those would tell you).
  case kSpikes:
    if (!career::refused(careerrules::Kit::Spikes) && !tacticsRow({"Spike strip ahead", "Lay a spike strip here"}))
      core::notify("Spikes are for a suspect in a vehicle.");
    break;
  case kSpikesHere:
    if (!career::refused(careerrules::Kit::Spikes) && !tacticsRow({"Lay a spike strip here"}))
      core::notify("Get out to lay a spike strip.");
    break;
  case kRoadblock:
    if (!career::refused(careerrules::Kit::Roadblock) && !tacticsRow({"Roadblock ahead"}))
      core::notify("A roadblock is for a suspect in a vehicle.");
    break;
  case kPit:
    if (career::refused(careerrules::Kit::Pit) || tacticsRow({"Request PIT authorization"}))
      break;
    if (pursuit::active() && tacticsAllowed("PIT authorized"))
      radio::say(core::fmt("%s, PIT is authorized, use caution.", radio::callsignSpoken().c_str()), true);
    else
      core::notify("PIT is for a suspect in a vehicle.");
    break;
  case kK9:
    if (!career::refused(careerrules::Kit::K9))
      k9::request();
    break;
  case kDogAfter: k9partner::sendAfter(); break;
  case kDogSniff: k9partner::sniff(); break;
  case kDogStay: k9partner::stay(); break;
  case kDogHeel: k9partner::heel(); break;
  case kStopTraffic: scene::stopTraffic(true, 50.f); break;
  case kOpenRoad: scene::stopTraffic(false); break;
  default: break;
  }
}

// Said to your dog, or to yourself (your flashlight, something to bag): not over the radio.
bool toDog(int id)
{
  return (id >= kDogAfter && id <= kDogHeel) || (id >= kBagIt && id <= kLightAway);
}

// What you've said so far, with someone in front of you: a radio command, or it starts the way one does.
bool soundsLikeRadio(const std::string& guess)
{
  if (radioIntent(guess))
    return true;
  std::string phrase;
  float score = 0.f;
  const int id = nearest(guess, &phrase, &score);
  return id >= 0 && id < kRadioCount && !toDog(id) && keyWords(guess).size() >= 2;
}

// It was for dispatch, and that only came out once you had finished: the hand goes up for a moment all the same.
void handToRadio()
{
  if (!g_toRadio && facingSomeone())
    shouldermic::gesture(1.3);
}

// Something said that isn't a command (small talk, roleplay): a fitting answer from the person you're talking to,
// by what you said and their mood, or from dispatch. FALSE when it was too short to be anything.
bool rpReply(const std::string& said)
{
  const std::string t = " " + spoken(said) + " ";
  const bool toRadio = radioIntent(said);
  int words = 0;
  for (size_t i = 1; i < t.size(); ++i)
    words += t[i] == ' ' && t[i - 1] != ' ' ? 1 : 0;
  if (words < 2)
    return false;
  auto has = [&](std::initializer_list<const char*> ks) {
    for (const char* k : ks)
      if (t.find(std::string(" ") + k + " ") != std::string::npos)
        return true;
    return false;
  };
  auto pick = [](std::initializer_list<const char*> l) { return std::string(*(l.begin() + core::randInt(0, int(l.size()) - 1))); };
  const bool thanks = has({"thank", "thanks", "appreciate"}), check = has({"radio"}) && has({"check"});
  const bool toPerson = !toRadio && facingSomeone();
  hud::heard(toPerson || thanks || check ? said : std::string(), toPerson || thanks || check);
  if (toRadio)
    handToRadio();
  if (!toPerson)
    hud::radio(radio::callsign(), said); // your transmission, on the radio card
  if (toPerson)
  {
    const int mood = persona::of(g_talkingTo).attitude; // 0 calm, 1 nervous, 2 hostile
    std::string line;
    if (has({"hello", "hi", "hey", "morning", "afternoon", "evening", "howdy"}))
      line = mood == 2 ? pick({"What do you want?", "Yeah, hi. What is it?", "Here we go..."})
           : mood == 1 ? pick({"H-hi, officer.", "Hello... is something wrong?", "Uh, hi. Evening."})
                       : pick({"Hello, officer.", "Hi there.", "Good evening, officer. What can I do for you?"});
    else if (has({"how", "doing", "day", "going"}) && has({"are", "is", "you", "your"}))
      line = mood == 2 ? pick({"It was fine until you showed up.", "Better if you let me go.", "Why do you care?"})
           : mood == 1 ? pick({"I'm... fine. Fine. Why?", "Okay, I guess. Am I in trouble?", "Been better, honestly."})
                       : pick({"Not bad, thanks. You?", "Pretty good, officer.", "Can't complain. Long day."});
    else if (has({"thank", "thanks", "appreciate", "cooperation"}))
      line = mood == 2 ? pick({"Whatever.", "Yeah, sure.", "Are we done?"})
                       : pick({"No problem.", "Sure thing, officer.", "You're welcome."});
    else if (has({"sorry", "apologize", "apologies"}))
      line = mood == 2 ? pick({"Sure you are.", "Save it."}) : pick({"It's okay.", "No worries.", "That's alright."});
    else if (has({"calm", "relax", "easy", "breathe"}))
      line = mood == 2 ? pick({"I am calm!", "Don't tell me to relax!", "I'm relaxed, man."})
           : mood == 1 ? pick({"Okay, okay. I'm calm.", "Sorry, I'm just nervous.", "Alright... I'm trying."})
                       : pick({"I'm calm, officer.", "No problem here.", "Sure, I'm good."});
    else if (has({"understand", "got", "clear", "hear"}))
      line = mood == 2 ? pick({"Yeah, I heard you.", "Loud and clear.", "I'm not deaf."})
                       : pick({"Yes, I understand.", "Yes, officer.", "Got it."});
    else if (has({"bye", "goodbye", "care", "safe", "luck"}))
      line = mood == 2 ? pick({"Yeah, yeah.", "Finally."}) : pick({"You too, officer.", "Thanks, you too.", "Take care."});
    else if (t.find('?') != std::string::npos || has({"what", "why", "where", "who", "when", "how", "do", "did", "are", "is"}))
      line = mood == 2 ? pick({"I don't have to answer that.", "Am I being detained?", "Talk to my lawyer.", "Why does it matter?"})
           : mood == 1 ? pick({"I... I don't know.", "Um, I'm not sure what you mean.", "Is that important?", "I'd rather not say."})
                       : pick({"I'm not sure, officer.", "Hmm, I don't really know.", "Can you say that another way?", "I don't think so."});
    else
      // It may have been an order that wasn't understood: nobody says "sure, officer" and then stands there.
      line = mood == 2 ? pick({"Uh huh.", "Whatever you say.", "Can I go now?", "Is this going to take long?"})
           : mood == 1 ? pick({"Um, I'm not sure what you mean.", "Is that important?"})
                       : pick({"Can you say that another way?", "I'm not sure, officer."});
    radio::pedSay(g_talkingTo, line, true);
    hud::dialogue(persona::name(g_talkingTo), mood, line, said);
    core::log("voice: roleplay to %s, answered \"%s\"", persona::name(g_talkingTo).c_str(), line.c_str());
    return true;
  }
  // Nobody in front of you: it went out on the radio. What dispatch can't make anything of isn't acknowledged: a "Copy"
  // to a "code four" that wasn't understood had you wait for something that never came.
  radio::chirp();
  const std::string cs = radio::callsignSpoken();
  std::string line;
  if (thanks)
    line = pick({"Copy, anytime.", "Anytime.", "Copy that."});
  else if (check)
    line = core::fmt("%s, loud and clear.", cs.c_str());
  else
    line = core::fmt("%s, say again.", cs.c_str());
  if (line.find(cs) == std::string::npos && core::chance(0.5f))
    line = cs + ", " + line;
  radio::say(line, true);
  core::log("voice: %s on the radio, dispatch \"%s\"", thanks || check ? "roleplay" : "not understood", line.c_str());
  return true;
}

ULONGLONG g_lastCommand = 0; // when the last one was understood (GetTickCount64)

void carryOut(Heard h)
{
  const radio::SaidIt said; // your own voice did the talking
  if (h.id == -3)
  {
    // The breath after a command isn't something you said.
    if (h.at < g_lastCommand + 1500)
      return;
    core::log("voice: heard something, but no command");
    hud::heard("", false);
    return;
  }
  if (h.id == -2)
  {
    // Free speech: matched to the nearest command on the list.
    std::string phrase;
    float score = 0.f;
    int id = nearest(h.text, &phrase, &score);
    const bool unsure = h.level < 0 && h.confidence < g_minConfidence;
    // For what's costly, words that only come near it have to be clear ones: "were good friends", at 0.02, was "we're good
    // here" and sent the units away.
    Heard like;
    like.id = id;
    like.text = phrase;
    if (!unsure && id >= 0 && score < 0.8f && h.confidence < kSureCostly && sureEnough(like) > kSure)
    {
      core::log("voice: free speech: not sure enough for \"%s\" (match %.2f, confidence %.2f)", phrase.c_str(), score, h.confidence);
      id = -1;
    }
    const std::string said = g_logSpeech ? " \"" + h.text + "\"" : std::string();
    if (unsure)
      core::log("voice: free speech%s not understood (confidence %.2f)", said.c_str(), h.confidence);
    else if (id < 0)
      core::log("voice: free speech%s is no command", said.c_str());
    else
      core::log("voice: free speech%s -> %s (match %.2f, confidence %.2f)", said.c_str(), phrase.c_str(), score, h.confidence);
    if (unsure)
    {
      hud::heard("", false);
      if (!facingSomeone() && wordCount(h.text) >= 2)
        radio::say(core::fmt("%s, say again.", radio::callsignSpoken().c_str()), true);
      return;
    }
    if (id < 0)
    {
      // Not a command: roleplay. The person in front of you (or dispatch) answers in kind.
      if (!rpReply(h.text))
        hud::heard("", false);
      return;
    }
    h.id = id;
    h.level = 0;
  }
  else
    core::log("voice: heard \"%s\" (command %d, confidence %.2f, level %d)%s", h.text.c_str(), h.id, h.confidence,
              h.level, h.second ? ", on the second look" : "");
  if (h.id < 0 || (h.level < 0 && h.confidence < g_minConfidence))
  {
    hud::heard("", false);
    return;
  }
  g_lastCommand = h.at;
  hud::heard(h.text, true);
  if (toDog(h.id))
    return runRadio(h.id, h.text);
  if (h.id < kRadioCount)
    hud::radio(radio::callsign(), h.text); // your transmission, on the radio card
  if (h.id < kRadioCount)
  {
    handToRadio();
    radio::chirp();
    runRadio(h.id, h.text);
    return;
  }
  if (!game::exists(g_talkingTo))
  {
    const size_t i = size_t(h.id - kPersonBase);
    if (h.id < kQuestionBase && i < personCmds().size() && game::exists(g_loudTo) &&
        !contacts::voiceAction(g_loudTo, personCmds()[i].labels))
      core::notify("That can't be done with them right now.");
    return;
  }
  if (h.id >= kQuestionBase)
  {
    const size_t i = size_t(h.id - kQuestionBase);
    if (i < g_questions.size() && !contacts::voiceAsk(g_talkingTo, g_questions[i]))
      core::notify("You can't ask them that now.");
    return;
  }
  const size_t i = size_t(h.id - kPersonBase);
  if (i < personCmds().size() && !contacts::voiceAction(g_talkingTo, personCmds()[i].labels))
    core::notify("That can't be done with them right now.");
}
} // namespace

void tick(double now)
{
  if (!g_loaded)
    loadSettings();
  const bool wasStalled = g_beat != 0 && stalled();
  g_listen = g_listen && !wasStalled; // before the beat: the recogniser thread mustn't open the microphone again
  g_beat = GetTickCount64();
  if (!g_enabled || g_state != 1)
    g_held = g_listen = false; // or the radio would wait for you to finish for good
  if (!g_enabled)
    return;
  if (wasStalled)
  {
    if (g_held)
      core::log("voice: the game stood still while you held push to talk: the microphone was closed");
    g_held = false;
    std::lock_guard<std::mutex> lock(g_mx);
    g_heard.clear();
  }
  // No microphone, or it was unplugged: looked for again now and then.
  if (g_state == -1 && g_reportedState && g_retry && !g_running && now >= g_retryAt)
    g_restart = true;
  // A new microphone: the old recogniser thread finishes, then a new one starts with it.
  if (g_restart && !g_running)
  {
    if (g_thread)
      CloseHandle(g_thread);
    g_thread = nullptr;
    g_quit = false;
    g_restart = false;
    g_state = 0;
    g_reportedState = false;
    g_built = false;
  }
  if (!g_thread && !g_quit)
  {
    // The thread holds a reference to this module and lets go of it as its very last step, so a reload never
    // unmaps code it's running (as the radio's sound threads).
    HMODULE self = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&voice::tick), &self))
    {
      g_running = true;
      g_thread = CreateThread(
          nullptr, 0,
          [](LPVOID m) -> DWORD {
            recogniser();
            g_running = false;
            FreeLibraryAndExitThread(static_cast<HMODULE>(m), 0);
            return 0;
          },
          self, 0, nullptr);
      if (!g_thread)
      {
        g_running = false;
        FreeLibrary(self);
        g_quit = true;
      }
    }
  }
  if (!g_reportedState && g_state != 0)
  {
    g_reportedState = true;
    if (g_state == 1)
    {
      g_quickRetry = true;
      g_toldOff = false;
      std::lock_guard<std::mutex> lock(g_mx);
      g_loggedFailure.clear();
      core::log("voice: ready, microphone: %s, free speech %s%s (hold %c or the pad's push-to-talk button and speak)",
                g_micName.c_str(), g_freeSpeech ? "on" : "off", g_twice ? " with a second look" : "", g_key);
    }
    else
    {
      g_retryAt = now + (g_quickRetry ? 3.0 : 30.0);
      g_quickRetry = false;
      std::lock_guard<std::mutex> lock(g_mx);
      if (g_failure != g_loggedFailure)
        core::log("voice: off: %s%s", g_failure.c_str(), g_retry ? "; looking for one again every 30 s" : "");
      g_loggedFailure = g_failure;
    }
  }
  if (g_state != 1)
  {
    // Said once: the button does nothing, and why.
    if (g_state == -1 && !g_toldOff && duty::on() && pttHeld())
    {
      g_toldOff = true;
      core::notify(g_noEnglish ? "Voice commands need Windows' English speech: Windows Settings > Time & language > Speech."
                   : g_retry   ? "Voice commands: no microphone found. Plug one in, or pick another in Settings."
                               : "Voice commands are off: Windows' speech recognition isn't available (see lpdfr.log).");
    }
    return;
  }

  const bool held = duty::on() && pttHeld();
  // The phrase list is kept ready while you're on duty (rebuilt when the person in front of you changes), so
  // listening starts the moment you press: building it on the press lost your first words.
  // (Not while the last words are still being heard after you let go: swapping the list then lost the end of the
  // sentence, or matched a question to the wrong person.)
  if (duty::on() && !held && !g_held && !g_listen && now >= g_nextBuild)
  {
    g_nextBuild = now + 0.5;
    if (listStale(contacts::voiceTarget()))
      buildGrammar(false);
  }
  if (held && !g_held)
  {
    g_toRadio = false;
    {
      std::lock_guard<std::mutex> lock(g_mx);
      g_guess.clear();
    }
    if (listStale(contacts::voiceTarget()))
      buildGrammar(true);
    g_listen = true;
    radio::chirp();
  }
  if (!held && g_held)
    g_stopAt = now + 0.8; // the end of what you said
  g_held = held;
  if (held && !g_toRadio && facingSomeone())
  {
    std::string guess;
    {
      std::lock_guard<std::mutex> lock(g_mx);
      guess.swap(g_guess);
    }
    g_toRadio = !guess.empty() && soundsLikeRadio(guess);
  }
  if (held)
    hud::listening(game::exists(g_talkingTo) && !g_toRadio ? persona::name(g_talkingTo) : std::string(), g_level.load());
  else
    g_level = 0;
  // Let go: the last words are still heard. Not when the menu opened or you left the game's window.
  const bool away = ui::menuUp() || !game::gameFocused();
  if (!held && g_listen && (now >= g_stopAt || away))
  {
    g_listen = false;
    g_nextBuild = std::max(g_nextBuild, now + 0.6); // what's still coming in belongs to the list it was heard with
  }

  std::vector<Heard> heard;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    heard.swap(g_heard);
  }
  if (!game::gameFocused())
    heard.clear(); // you're in another window: nothing said is meant for the game
  const ULONGLONG ms = GetTickCount64();
  for (const Heard& h : heard)
    if (h.at + kStaleMs >= ms) // said long ago (the script was held up): no longer meant
      carryOut(h);
}

void shutdown(bool wait)
{
  g_quit = true;
  g_listen = false;
  if (g_keysAsked)
  {
    g_keysAsked = false;
    keyboardHandlerUnregister(onKey);
  }
  // Before a reload (outside the loader lock): let the recogniser close the microphone and finish.
  for (int waited = 0; wait && g_running && waited < 2000; waited += 10)
    Sleep(10);
  if (g_thread)
  {
    CloseHandle(g_thread);
    g_thread = nullptr;
  }
}

void reload()
{
  g_loaded = false;
}

std::vector<std::string> micNames()
{
  std::vector<std::string> out = {"Windows default"};
  std::lock_guard<std::mutex> lock(g_mx);
  for (const Mic& m : g_mics)
    out.push_back(m.name);
  return out;
}

int micIndex()
{
  std::lock_guard<std::mutex> lock(g_mx);
  for (size_t i = 0; i < g_mics.size(); ++i)
    if (!g_micId.empty() && g_mics[i].id == g_micId)
      return int(i) + 1;
  return 0;
}

void setMic(int index)
{
  std::string id;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (index > 0 && size_t(index) <= g_mics.size())
      g_micId = g_mics[size_t(index) - 1].id;
    else
      g_micId.clear();
    id = narrow(g_micId.c_str());
  }
  core::Ini ini;
  ini.load(core::iniPath());
  ini.set("voice_mic", id);
  ini.save(core::iniPath());
  if (g_thread)
  {
    g_restart = true;
    g_quit = true;
    g_listen = false;
  }
}

std::string example()
{
  // Every one of these is a phrase of the list.
  const auto say = [](const char* phrase) { return core::fmt("Try \"%s\"", phrase); };
  if (callouts::pending())
    return say("show me en route");
  const Ped p = contacts::voiceTarget();
  const bool facing = game::exists(p) && !game::dead(p);
  if (facing && contacts::isStopped(p))
  {
    if (!persona::identified(p))
      return say("license and registration");
    if (game::inVehicle(p))
      return say(contacts::plateRun(p) ? "step out of the vehicle" : "run the plate");
    return say(contacts::highRisk(p) ? "walk back to me" : "you're free to go"); // (no letting go in a high-risk stop)
  }
  if (pursuit::active())
  {
    Vehicle heli;
    if (career::unlocked(careerrules::Kit::Air) && !backup::airUnit(&heli))
      return say("requesting air support");
    if (career::unlocked(careerrules::Kit::Spikes) && tacticsAllowed("Spike strip ahead"))
      return say("I need a spike strip");
    return say("requesting units for the pursuit");
  }
  if (contacts::custodyCount() > 0 && !transport::allTaken())
    return say("I need a transport");
  std::string title, where;
  float away = 0.f;
  bool code3 = false;
  const bool scene = callouts::status(&title, &away, &where, &code3) == 3;
  if (callouts::wrappingUp() || (scene && callouts::suspectsLeft() == 0))
    return say("code four");
  if (facing && !contacts::inCustody(p))
    return say("can I talk to you");
  const Ped ahead = contacts::interactionTarget();
  if (!scene && game::exists(ahead) && game::inVehicle(ahead) && !contacts::inCustody(ahead))
    return say("traffic stop");
  if (callouts::busy())
    return say("show me ten eight");
  if (!scene && backup::count() > 0)
    return say("units can clear");
  return say("requesting backup");
}

bool freeSpeech()
{
  return g_freeSpeech;
}

bool transmitting()
{
  return g_held || g_listen;
}

bool onRadio()
{
  return g_held && (g_toRadio || !facingSomeone());
}

void setFreeSpeech(bool on)
{
  g_freeSpeech = on;
  core::Ini ini;
  ini.load(core::iniPath());
  ini.seti("voice_free_speech", on ? 1 : 0);
  ini.save(core::iniPath());
  if (g_thread)
  {
    g_restart = true;
    g_quit = true;
    g_listen = false;
  }
}
} // namespace voice
