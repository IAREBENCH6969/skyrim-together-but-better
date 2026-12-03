# Hearthfire co-op data

`Code/client/Services/HearthfireData.h` lists, for each Hearthfire house, the references its quest switches on and off
while the house is built, read from HearthFires.esm. HearthfireService (client) shares which of them are on.

Regenerate it (Python 3, no packages needed):

    python -I generate_hearthfire_data.py "<Skyrim>\Data\HearthFires.esm" ..\..\Code\client\Services\HearthfireData.h

`esm.py` reads plugin records (zlib-compressed ones too), `vmad.py` reads the Papyrus script properties on them.
