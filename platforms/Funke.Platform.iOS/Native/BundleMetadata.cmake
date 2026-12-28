# Only text nodes need encoding. The orientation list already contains plist elements.
foreach(_key APP_NAME VERSION BUILD_NUMBER BUNDLE_ID)
    string(REPLACE "&" "&amp;" _text "${FUNKE_${_key}}")
    string(REPLACE "<" "&lt;" _text "${_text}")
    string(REPLACE ">" "&gt;" FUNKE_PLIST_${_key} "${_text}")
endforeach()
