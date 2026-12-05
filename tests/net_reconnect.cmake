# Staying connected over real UDP (docs/multiplayer.md#staying-connected):
# px-server and a bot at the same time (a pipeline runs both); the bot sends
# and reads nothing for 20 seconds (servers give up on a connection after at
# most 10), so the server notices its connection is lost and keeps its place, then it reconnects and must be back in that place.
#   cmake -DSERVER=... -DBOT=... -DPROJECT=... -DPORT=... -P net_reconnect.cmake
execute_process(
    COMMAND "${SERVER}" "${PROJECT}" --port ${PORT} --ticks 2700 --no-lan --no-share --no-websocket
    COMMAND "${BOT}" "${PROJECT}" --connect 127.0.0.1:${PORT} --name Tunnel --ticks 600
            --vanish-at 120 --vanish-for 20 --expect-resumed
    RESULTS_VARIABLE results
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
message("${out}${err}")
list(GET results 0 server)
list(GET results 1 bot)
if(NOT server EQUAL 0 OR NOT bot EQUAL 0)
    message(FATAL_ERROR "net_reconnect: server exit ${server}, bot exit ${bot}")
endif()
if(NOT out MATCHES "in the same place")
    message(FATAL_ERROR "net_reconnect: the bot did not come back to its place")
endif()
