#pragma once
class ISE_Abstract;
void compiler_factory_initialize();
ISE_Abstract* compiler_create_entity(const char* section);
void compiler_destroy_entity(ISE_Abstract*& entity);
