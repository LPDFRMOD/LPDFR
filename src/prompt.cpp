// The Context button's jobs and questions: "Close the road", "10-99? Call for help", a thumbs up. Offered every frame
// they stand. While the LT command panel is up, A on a controller belongs to the panel, so what's offered is the panel's
// first row then; without the panel it's a hint at the bottom and the button does it.
#include "input.h"
#include "police.h"
#include "ui.h"

namespace prompt
{
namespace
{
std::vector<contacts::ContextAction> g_offers; // this frame's
}

bool offer(const std::string& text, const std::function<void()>& act)
{
  if (ui::isOpen())
    return false;
  if (g_offers.empty() && input::pressed(input::Action::Context)) // (one at a time: the first asked has the button)
  {
    act();
    return true;
  }
  input::contextPromptUp(); // (with the command panel up too: the key answers it there as well)
  if (!input::contextMode() && g_offers.empty())
    ui::hint(input::Action::Context, text);
  for (const contacts::ContextAction& o : g_offers)
    if (o.label == text)
      return false;
  g_offers.push_back({text, act});
  return false;
}

std::vector<contacts::ContextAction> take()
{
  std::vector<contacts::ContextAction> out;
  out.swap(g_offers);
  return out;
}
} // namespace prompt
