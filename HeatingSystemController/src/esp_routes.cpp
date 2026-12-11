#include "platform_compat.h"

extern void handleWebUserInterfaceRequest();

void setupWebRoutes(ESP8266WebServer &server) {
    server.on("/chunk-ZLSRN73A.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-PWWITN6M.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-P6D6VAVW.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/styles-57STMZLU.css", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-Q5YEDUSN.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-AGSYYVRG.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/polyfills-5CFQRCPP.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-JIMOIFB4.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-GMWBV733.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-TP2K7C2K.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/favicon.ico", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-NNS77KZ4.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/config.json", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-OSQMNGTH.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-UZWZQWXA.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-ORA2LJA7.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-NDDOA2NW.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/main-3ZTFBPXH.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-L6EGDXNG.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-ZNCVTDUY.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/3rdpartylicenses.txt", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-3RKIWRIW.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-ADT4NMAZ.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/index.html", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/build-info.json", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-VARRCPRP.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-HEIKV2EE.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-SSXTYZEZ.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-BQHQDRM4.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-MMRRFLPQ.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-CPYLWTCT.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-QATW22KT.js", HTTP_GET, handleWebUserInterfaceRequest);
    server.on("/chunk-MAM6PVDH.js", HTTP_GET, handleWebUserInterfaceRequest);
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
