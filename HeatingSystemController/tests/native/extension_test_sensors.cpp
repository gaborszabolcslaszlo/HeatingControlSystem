#include "../../extensions/shared/test_sensors.h"
#include <cassert>
#include <cstdio>
int main() {
    JsonDocument request;
    std::string error;
    const auto parse = [&](const char *json) {
        assert(!deserializeJson(request,json));
        return validateTestSensors(request.as<JsonVariantConst>(),error);
    };
    assert(parse("{\"2814576B00000059\":0,\"2832B643D42F2A25\":null}"));
    assert(parse("{}"));
    assert(parse("{\"2814576B00000059\":-55}"));
    assert(parse("{\"2814576B00000059\":125}"));
    assert(!parse("{\"2814576B00000059\":126}"));
    assert(!parse("{\"2814576B00000059\":-56}"));
    assert(!parse("{\"2814576B00000059\":\"20\"}"));
    assert(!parse("{\"2814576B00000059\":true}"));
    assert(!parse("{\"bad-id\":20}"));
    assert(!parse("{\"2814576b00000059\":20}"));
    assert(!parse("[]"));
    assert(!parse("null"));
    request.clear(); request.to<JsonObject>();
    for (unsigned i=0;i<33;++i) {
        char id[17]; snprintf(id,sizeof(id),"28%014X",i); request[id]=20;
    }
    assert(!validateTestSensors(request.as<JsonVariantConst>(),error));
    puts("Extension simulated sensor validation tests passed");
}
