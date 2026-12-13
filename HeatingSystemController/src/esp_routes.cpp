#include "platform_compat.h"

extern void handleWebUserInterfaceRequest();

void setupWebRoutes(ESP8266WebServer &server) {
    server.on("/chunk-KEBBPZKN.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-LPQ2ZABH.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-DPLSLAQT.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-KUZ4NY2L.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-Y5C2A6QE.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-J7Y47PRS.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/styles-57STMZLU.css", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-V3O6OCZW.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-NKH5UA4G.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/polyfills-5CFQRCPP.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-ISI6AL4A.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/favicon.ico", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/config.json", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-OSQMNGTH.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/main-LG4Z5TFW.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-KLK6SKA2.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-DRCB7NLQ.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-5VMX5W54.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-L6EGDXNG.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/3rdpartylicenses.txt", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-3RKIWRIW.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-VRWEG4LY.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-TP7TTFRU.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-6NMC6ZCZ.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/index.html", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/build-info.json", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-OM22CL56.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-2SYTMV3B.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-KPP6K7GG.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-I4PYKPQM.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-FGGBUKLB.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-F4BUGHS3.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-7PQYTXGS.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-QATW22KT.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-5OUQKWEH.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-PFBWNUGC.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/prerendered-routes.json", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/img/flag-en.svg", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/img/flag-ro.svg", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/img/jsoneditor-icons.svg", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/img/flag-hu.svg", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/mock-/testconfig.json", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/media/flag-en.svg", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/media/flag-ro.svg", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/media/flag-hu.svg", HTTP_GET, handleWebUserInterfaceRequest);
}
