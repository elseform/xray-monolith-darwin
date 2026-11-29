#pragma once
class CSE_Abstract;
class XrSEFactoryManager
{
public:
 CSE_Abstract* create_entity(LPCSTR section);
 void destroy_entity(CSE_Abstract*& entity);
 void reload();
};
extern XrSEFactoryManager* g_SEFactoryManager;
