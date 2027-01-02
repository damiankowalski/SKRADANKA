# The duel's dedicated server (docs/Multiplayer.md, "The server alone"). Here with the whole engine linked, for the tests; what goes to a
# machine without a graphics card is built with -DPENUMBRA_SERVER_ONLY=ON (Tools/BuildServer.sh).
add_executable(PenumbraServer src/ServerMain.cpp)
penumbra_configure_target(PenumbraServer)
target_link_libraries(PenumbraServer PRIVATE Penumbra)
