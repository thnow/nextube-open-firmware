#pragma once
// Web UI and JSON API on port 80. See README ("Web UI") for the endpoints.
//
// Access rules:
//  - Clients on the setup AP are trusted (they had to read the AP key off the
//    panels, i.e. they have physical access). This is also the password reset.
//  - Otherwise HTTP Basic auth, user "admin", password checked against a
//    PBKDF2 hash in /oss/settings.json.
//  - As long as no password is set, LAN clients may only see the status and
//    set the password (trust on first use).
namespace web {

void begin();
void loop();

}  // namespace web
