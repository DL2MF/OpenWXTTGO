#if FEATURE_OPENWX       // OpenWX version
  const char *version_name = "rdzTTGOowx";
  const char *version_id = "DL2MF-20220615";
  const char *map_name = "OpenWX";  
  const int SPIFFS_MAJOR=2;
  const int SPIFFS_MINOR=22;
#else                   // DL9RDZ version
  const char *version_name = "rdzTTGOsonde";
  const char *version_id = "devel20220531";
  const char *map_name = "Map";    

  const int SPIFFS_MAJOR=2;
  const int SPIFFS_MINOR=16;
#endif
