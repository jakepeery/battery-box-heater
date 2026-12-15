// The web page and the JSON API. The list of calls is in docs/DESIGN.md, "API".
#pragma once

namespace web {

void begin();

// Around an update of the web files that doesn't come through the web page.
void stopPages();
void startPages();  // does nothing if they're already available

}  // namespace web
