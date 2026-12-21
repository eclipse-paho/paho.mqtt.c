project(mqtt-tests C)

set(MQTT_TEST_BROKER "tcp://localhost:1883" CACHE STRING "Hostname of a test MQTT broker to use")
set(MQTT_WS_TEST_BROKER "ws://localhost:1883" CACHE STRING "WebSocket connection to a test MQTT broker")
set(MQTT_TEST_PROXY "tcp://localhost:1884" CACHE STRING "Hostname of the test proxy to use")
set(MQTT_WS_TEST_PROXY "tcp://localhost:1884" CACHE STRING "WebSocket connection of a test proxy to use")
set(MQTT_SSL_HOSTNAME "localhost" CACHE STRING "Hostname of a test SSL MQTT broker to use")

set(CERTDIR ${CMAKE_SOURCE_DIR}/test/ssl)

if(WIN32)
	set(LIBS_SYSTEM ws2_32)
elseif(UNIX)
	if(CMAKE_SYSTEM_NAME MATCHES "Linux")
		set(LIBS_SYSTEM c dl pthread)
	elseif (CMAKE_SYSTEM_NAME MATCHES "FreeBSD")
		set(LIBS_SYSTEM compat pthread)
	else()
		set(LIBS_SYSTEM c pthread)
	endif()
endif()

add_executable(
	thread
	thread.c ../src/Thread.c
)

set_target_properties(
  thread PROPERTIES
  COMPILE_DEFINITIONS "NOSTACKTRACE;NOLOG_MESSAGES" 
)

target_link_libraries(
	thread 
	${LIBS_SYSTEM}
)

if(PAHO_BUILD_STATIC)
	add_executable(test1-static test1.c)
	target_link_libraries(test1-static paho-mqtt3c-static)
	
	add_test(
		NAME test1-1-single-thread-client-static
		COMMAND "test1-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test1-2-multithread-callbacks-static
		COMMAND "test1-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test1-3-connack-return-codes-static
		COMMAND "test1-static" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test1-4-client-persistence-static
		COMMAND "test1-static" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test1-5-disconnect-with-quiesce-static
		COMMAND "test1-static" "--test_no" "5" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test1-6-connlost-will-message-static
		COMMAND "test1-static" "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test1-7-connlost-binary-will-message-static
		COMMAND "test1-static" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	set_tests_properties(
		test1-1-single-thread-client-static
		test1-2-multithread-callbacks-static
		test1-3-connack-return-codes-static
		test1-4-client-persistence-static
		test1-5-disconnect-with-quiesce-static
		test1-6-connlost-will-message-static
		test1-7-connlost-binary-will-message-static
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test1 test1.c)
	target_link_libraries(test1 paho-mqtt3c)
	
	if(WIN32)
    add_custom_command(
      TARGET test1 PRE_BUILD
      COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/dll-copy.cmake
      COMMENT "Copying DLLs to test directory"
    )
	endif()
	
	add_test(
		NAME test1-1-single-thread-client
		COMMAND "test1" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
 
	add_test(
		NAME test1-2-multithread-callbacks
		COMMAND "test1" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
 
	add_test(
		NAME test1-3-connack-return-codes
		COMMAND "test1" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test1-4-client-persistence
		COMMAND "test1" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test1-5-disconnect-with-quiesce
		COMMAND "test1" "--test_no" "5" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test1-6-connlost-will-message
		COMMAND "test1" "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test1-7-connlost-binary-will-message
		COMMAND "test1" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	set_tests_properties(
		test1-1-single-thread-client
		test1-2-multithread-callbacks
		test1-3-connack-return-codes
		test1-4-client-persistence
		test1-5-disconnect-with-quiesce
		test1-6-connlost-will-message
		test1-7-connlost-binary-will-message
		PROPERTIES TIMEOUT 540
	)
	
	add_test(
    NAME test1-1-ws-single-thread-client
    COMMAND "test1" "--test_no" "1" "--connection" ${MQTT_WS_TEST_BROKER}
  )
    
  add_test(
    NAME test1-2-ws-multithread-callbacks
    COMMAND "test1" "--test_no" "2" "--connection" ${MQTT_WS_TEST_BROKER}
  )
    
  add_test(
    NAME test1-3-ws-connack-return-codes
    COMMAND "test1" "--test_no" "3" "--connection" ${MQTT_WS_TEST_BROKER}
  )

  add_test(
    NAME test1-4-ws-client-persistence
    COMMAND "test1" "--test_no" "4" "--connection" ${MQTT_WS_TEST_BROKER}
  )

  add_test(
    NAME test1-5-ws-disconnect-with-quiesce
    COMMAND "test1" "--test_no" "5" "--connection" ${MQTT_WS_TEST_BROKER}
  )

  add_test(
    NAME test1-6-ws-connlost-will-message
    COMMAND "test1" "--test_no" "6" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )

  add_test(
    NAME test1-7-ws-connlost-binary-will-message
    COMMAND "test1" "--test_no" "7" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  set_tests_properties(
    test1-1-ws-single-thread-client
    test1-2-ws-multithread-callbacks
    test1-3-ws-connack-return-codes
    test1-4-ws-client-persistence
    test1-5-ws-disconnect-with-quiesce
    test1-6-ws-connlost-will-message
    test1-7-ws-connlost-binary-will-message
    PROPERTIES TIMEOUT 540
  )
endif()


if(PAHO_BUILD_STATIC)
	add_executable(test15-static test15.c)
	target_link_libraries(test15-static paho-mqtt3c-static)

	add_test(
		NAME test15-1-single-thread-client-static
		COMMAND "test15-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-2-multithread-callbacks-static
		COMMAND "test15-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-3-connack-return-codes-static
		COMMAND "test15-static" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-4-client-persistence-static
		COMMAND "test15-static" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-5-disconnect-with-quiesce-static
		COMMAND "test15-static" "--test_no" "5" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-6-connlost-will-message-static
		COMMAND "test15-static" "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-7-connlost-binary-will-message-static
		COMMAND "test15-static" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)

	set_tests_properties(
		test15-1-single-thread-client-static
		test15-2-multithread-callbacks-static
		test15-3-connack-return-codes-static
		test15-4-client-persistence-static
		test15-5-disconnect-with-quiesce-static
		test15-6-connlost-will-message-static
		test15-7-connlost-binary-will-message-static
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test15 test15.c)
	target_link_libraries(test15 paho-mqtt3c)

  add_test(
		NAME test15-1-single-thread-client
		COMMAND "test15" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-2-multithread-callbacks
		COMMAND "test15" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-3-connack-return-codes
		COMMAND "test15" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-4-client-persistence
		COMMAND "test15" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-5-disconnect-with-quiesce
		COMMAND "test15" "--test_no" "5" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-6-connlost-will-message
		COMMAND "test15" "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test15-7-connlost-binary-will-message
		COMMAND "test15" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)

	set_tests_properties(
		test15-1-single-thread-client
		test15-2-multithread-callbacks
		test15-3-connack-return-codes
		test15-4-client-persistence
		test15-5-disconnect-with-quiesce
		test15-6-connlost-will-message
		test15-7-connlost-binary-will-message
		PROPERTIES TIMEOUT 540
	)

  add_test(
    NAME test15-1-ws-single-thread-client
    COMMAND "test15" "--test_no" "1" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  add_test(
    NAME test15-2-ws-multithread-callbacks
    COMMAND "test15" "--test_no" "2" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )

  add_test(
    NAME test15-3-ws-connack-return-codes
    COMMAND "test15" "--test_no" "3" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  add_test(
    NAME test15-4-ws-client-persistence
    COMMAND "test15" "--test_no" "4" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  add_test(
    NAME test15-5-ws-disconnect-with-quiesce
    COMMAND "test15" "--test_no" "5" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  add_test(
    NAME test15-6-ws-connlost-will-message
    COMMAND "test15" "--test_no" "6" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  add_test(
    NAME test15-7-ws-connlost-binary-will-message
    COMMAND "test15" "--test_no" "7" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )

  set_tests_properties(
    test15-1-ws-single-thread-client
    test15-2-ws-multithread-callbacks
    test15-3-ws-connack-return-codes
    test15-4-ws-client-persistence
    test15-5-ws-disconnect-with-quiesce
    test15-6-ws-connlost-will-message
    test15-7-ws-connlost-binary-will-message
    PROPERTIES TIMEOUT 540
  )
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test2-static test2.c)
	target_link_libraries(test2-static paho-mqtt3c-static)
	
	add_test(
		NAME test2-1-multiple-threads-single-client-static
		COMMAND test2-static "--connection" ${MQTT_TEST_BROKER}
	)
	
	set_tests_properties(
		test2-1-multiple-threads-single-client-static
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test2 test2.c)
	target_link_libraries(test2 paho-mqtt3c)
	
  add_test(
    NAME test2-1-multiple-threads-single-client
    COMMAND test2 "--connection" ${MQTT_TEST_BROKER}
  )

  add_test(
    NAME test2-1-ws-multiple-threads-single-client
    COMMAND test2 "--connection" ${MQTT_WS_TEST_BROKER}
	)

	set_tests_properties(
    test2-1-multiple-threads-single-client
    test2-1-ws-multiple-threads-single-client
    PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_WITH_SSL OR PAHO_WITH_LIBRESSL)

	if(PAHO_BUILD_STATIC)
		add_executable(test3-static test3.c)
		target_link_libraries(test3-static paho-mqtt3cs-static)
		
		add_test(
			NAME test3-1-ssl-conn-to-non-SSL-broker-static
			COMMAND test3-static "--test_no" "1" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-2as-mutual-ssl-auth-single-thread-static
			COMMAND test3-static "--test_no" "2" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-2am-mutual-ssl-auth-multi-thread-static
			COMMAND test3-static "--test_no" "3" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-2b-mutual-ssl-broker-missing-client-cert-static
			COMMAND test3-static "--test_no" "4" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-2c-mutual-ssl-client-missing-broker-cert-static
			COMMAND test3-static "--test_no" "5" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
    add_test(
      NAME test3-2e-ssl-with-ha-static
      COMMAND test3-static "--test_no" "12" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"   "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test3-2e-ws-ssl-with-ha-static
      COMMAND test3-static "--test_no" "12" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"   "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
		
		add_test(
			NAME test3-3as-broker-auth-server-cert-in-client-store-single-thread-static
			COMMAND test3-static "--test_no" "6" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-3am-broker-auth-server-cert-in-client-store-multi-thread-static
			COMMAND test3-static "--test_no" "7" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-3b-broker-auth-client-missing-broker-cert-static
			COMMAND test3-static "--test_no" "8" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-4s-broker-auth-accept-invalid-certificate-single-thread-static
			COMMAND test3-static "--test_no" "9" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-4m-broker-auth-accept-invalid-certificate-multi-thread-static
			COMMAND test3-static "--test_no" "10" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		#add_test(
		#	NAME test3-6-psk-ssl-auth-static
		#	COMMAND test3-static "--test_no" "11" "--hostname" ${MQTT_SSL_HOSTNAME}
		#)
		
		set_tests_properties(
			test3-1-ssl-conn-to-non-SSL-broker-static
			test3-2as-mutual-ssl-auth-single-thread-static
			test3-2am-mutual-ssl-auth-multi-thread-static
			test3-2b-mutual-ssl-broker-missing-client-cert-static
			test3-2c-mutual-ssl-client-missing-broker-cert-static
			test3-2e-ssl-with-ha-static
			test3-2e-ws-ssl-with-ha-static
			test3-3as-broker-auth-server-cert-in-client-store-single-thread-static
			test3-3am-broker-auth-server-cert-in-client-store-multi-thread-static
			test3-3b-broker-auth-client-missing-broker-cert-static
			test3-4s-broker-auth-accept-invalid-certificate-single-thread-static
			test3-4m-broker-auth-accept-invalid-certificate-multi-thread-static
		#	test3-6-psk-ssl-auth-static
			PROPERTIES TIMEOUT 540
		)
	endif()
	
	if(PAHO_BUILD_SHARED)
		add_executable(test3 test3.c)
		target_link_libraries(test3 paho-mqtt3cs)
	
		add_test(
			NAME test3-1-ssl-conn-to-non-SSL-broker
			COMMAND test3 "--test_no" "1" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-2as-mutual-ssl-auth-single-thread
			COMMAND test3 "--test_no" "2" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-2am-mutual-ssl-auth-multi-thread
			COMMAND test3 "--test_no" "3" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-2b-mutual-ssl-broker-missing-client-cert
			COMMAND test3 "--test_no" "4" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-2c-mutual-ssl-client-missing-broker-cert
			COMMAND test3 "--test_no" "5" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
    add_test(
      NAME test3-2e-ssl-with-ha
      COMMAND test3 "--test_no" "12" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"   "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        	
    add_test(
      NAME test3-3as-broker-auth-server-cert-in-client-store-single-thread
      COMMAND test3 "--test_no" "6" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
    )
		
		add_test(
      NAME test3-3am-broker-auth-server-cert-in-client-store-multi-thread
			COMMAND test3 "--test_no" "7" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-3b-broker-auth-client-missing-broker-cert
			COMMAND test3 "--test_no" "8" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-4s-broker-auth-accept-invalid-certificate-single-thread
			COMMAND test3 "--test_no" "9" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test3-4m-broker-auth-accept-invalid-certificate-multi-thread
			COMMAND test3 "--test_no" "10" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	"${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		#add_test(
		#	NAME test3-6-psk-ssl-auth
		#	COMMAND test3 "--test_no" "11" "--hostname" ${MQTT_SSL_HOSTNAME}
		#)
		
    set_tests_properties(
      test3-1-ssl-conn-to-non-SSL-broker
			test3-2as-mutual-ssl-auth-single-thread
			test3-2am-mutual-ssl-auth-multi-thread
			test3-2b-mutual-ssl-broker-missing-client-cert
			test3-2c-mutual-ssl-client-missing-broker-cert
			test3-2e-ssl-with-ha
			test3-3as-broker-auth-server-cert-in-client-store-single-thread
			test3-3am-broker-auth-server-cert-in-client-store-multi-thread
			test3-3b-broker-auth-client-missing-broker-cert
			test3-4s-broker-auth-accept-invalid-certificate-single-thread
			test3-4m-broker-auth-accept-invalid-certificate-multi-thread
		#	test3-6-psk-ssl-auth
			PROPERTIES TIMEOUT 540
		)
		
    add_test(
      NAME test3-1-ws-ssl-conn-to-non-SSL-broker
      COMMAND test3 "--test_no" "1" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"  "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
      )

    add_test(
      NAME test3-2as-ws-mutual-ssl-auth-single-thread
      COMMAND test3 "--test_no" "2" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"  "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test3-2am-ws-mutual-ssl-auth-multi-thread
      COMMAND test3 "--test_no" "3" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"  "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test3-2b-ws-mutual-ssl-broker-missing-client-cert
      COMMAND test3 "--test_no" "4" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"  "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test3-2c-ws-mutual-ssl-client-missing-broker-cert
      COMMAND test3 "--test_no" "5" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"  "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
               
    add_test(
      NAME test3-2e-ws-ssl-with-ha
      COMMAND test3 "--test_no" "12" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"   "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test3-3as-ws-broker-auth-server-cert-in-client-store-single-thread
      COMMAND test3 "--test_no" "6" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"  "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test3-3am-ws-broker-auth-server-cert-in-client-store-multi-thread
      COMMAND test3 "--test_no" "7" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"  "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test3-3b-ws-broker-auth-client-missing-broker-cert
      COMMAND test3 "--test_no" "8" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"  "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test3-4s-ws-broker-auth-accept-invalid-certificate-single-thread
      COMMAND test3 "--test_no" "9" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"  "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test3-4m-ws-broker-auth-accept-invalid-certificate-multi-thread
      COMMAND test3 "--test_no" "10" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key" "${CERTDIR}/client.pem" "--server_key"  "${CERTDIR}/test-root-ca.crt"
    )
        
    #add_test(
    #   NAME test3-6-ws-psk-ssl-auth
    #   COMMAND test3 "--test_no" "11" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME}
    #)
        
    set_tests_properties(
      test3-1-ws-ssl-conn-to-non-SSL-broker
      test3-2as-ws-mutual-ssl-auth-single-thread
      test3-2am-ws-mutual-ssl-auth-multi-thread
      test3-2b-ws-mutual-ssl-broker-missing-client-cert
      test3-2c-ws-mutual-ssl-client-missing-broker-cert
      test3-2e-ws-ssl-with-ha
      test3-3as-ws-broker-auth-server-cert-in-client-store-single-thread
      test3-3am-ws-broker-auth-server-cert-in-client-store-multi-thread
      test3-3b-ws-broker-auth-client-missing-broker-cert
      test3-4s-ws-broker-auth-accept-invalid-certificate-single-thread
      test3-4m-ws-broker-auth-accept-invalid-certificate-multi-thread
      #   test3-6-psk-ssl-auth
      PROPERTIES TIMEOUT 540
    )
	endif()
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test4-static test4.c)
	target_link_libraries(test4-static paho-mqtt3a-static)
	
	add_test(
		NAME test4-1-basic-connect-subscribe-receive-static
		COMMAND test4-static "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-2-connect-timeout-static
		COMMAND test4-static "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-3-multiple-client-objs-simultaneous-working-static
		COMMAND test4-static "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-4-send-receive-big-messages-static
		COMMAND test4-static "--test_no" "4" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-5-connack-return-codes-static
		COMMAND test4-static "--test_no" "5" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-6-ha-connections-static
		COMMAND test4-static "--test_no" "6" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-7-pending-tokens-static
		COMMAND test4-static "--test_no" "7" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-8-incomplete-commands-requests-static
		COMMAND test4-static "--test_no" "8" "--connection" ${MQTT_TEST_BROKER}
	)
	
	set_tests_properties(
		test4-1-basic-connect-subscribe-receive-static
		test4-2-connect-timeout-static
		test4-3-multiple-client-objs-simultaneous-working-static
		test4-4-send-receive-big-messages-static
		test4-5-connack-return-codes-static
		test4-6-ha-connections-static
		test4-7-pending-tokens-static
		test4-8-incomplete-commands-requests-static
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test4 test4.c)
	target_link_libraries(test4 paho-mqtt3a)

	add_test(
		NAME test4-1-basic-connect-subscribe-receive
		COMMAND test4 "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-2-connect-timeout
		COMMAND test4 "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-3-multiple-client-objs-simultaneous-working
		COMMAND test4 "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-4-send-receive-big-messages
		COMMAND test4 "--test_no" "4" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-5-connack-return-codes
		COMMAND test4 "--test_no" "5" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-6-ha-connections
		COMMAND test4 "--test_no" "6" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-7-pending-tokens
		COMMAND test4 "--test_no" "7" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test4-8-incomplete-commands-requests
		COMMAND test4 "--test_no" "8" "--connection" ${MQTT_TEST_BROKER}
	)
	
	set_tests_properties(
		test4-1-basic-connect-subscribe-receive
		test4-2-connect-timeout
		test4-3-multiple-client-objs-simultaneous-working
		test4-4-send-receive-big-messages
		test4-5-connack-return-codes
		test4-6-ha-connections
		test4-7-pending-tokens
		test4-8-incomplete-commands-requests
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test45-static test45.c)
	target_link_libraries(test45-static paho-mqtt3a-static)
	
	add_test(
		NAME test45-1-basic-connect-subscribe-receive-static
		COMMAND test45-static "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-2-connect-timeout-static
		COMMAND test45-static "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-3-multiple-client-objs-simultaneous-working-static
		COMMAND test45-static "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-4-send-receive-big-messages-static
		COMMAND test45-static "--test_no" "4" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-5-connack-return-codes-static
		COMMAND test45-static "--test_no" "5" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-6-ha-connections-static
		COMMAND test45-static "--test_no" "6" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-7-pending-tokens-static
		COMMAND test45-static "--test_no" "7" "--connection" ${MQTT_TEST_BROKER} 
	)
	
	add_test(
		NAME test45-8-incomplete-commands-requests-static
		COMMAND test45-static "--test_no" "8" "--connection" ${MQTT_TEST_BROKER}
	)
	
	set_tests_properties(
		test45-1-basic-connect-subscribe-receive-static
		test45-2-connect-timeout-static
		test45-3-multiple-client-objs-simultaneous-working-static
		test45-4-send-receive-big-messages-static
		test45-5-connack-return-codes-static
		test45-6-ha-connections-static
		test45-7-pending-tokens-static
		test45-8-incomplete-commands-requests-static
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test45 test45.c)
	target_link_libraries(test45 paho-mqtt3a)

	add_test(
		NAME test45-1-basic-connect-subscribe-receive
		COMMAND test45 "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-2-connect-timeout
		COMMAND test45 "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-3-multiple-client-objs-simultaneous-working
		COMMAND test45 "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-4-send-receive-big-messages
		COMMAND test45 "--test_no" "4" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-5-connack-return-codes
		COMMAND test45 "--test_no" "5" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-6-ha-connections
		COMMAND test45 "--test_no" "6" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test45-7-pending-tokens
		COMMAND test45 "--test_no" "7" "--connection" ${MQTT_TEST_BROKER} 
	)
	
	add_test(
		NAME test45-8-incomplete-commands-requests
		COMMAND test45 "--test_no" "8" "--connection" ${MQTT_TEST_BROKER}
	)
	
	set_tests_properties(
		test45-1-basic-connect-subscribe-receive
		test45-2-connect-timeout
		test45-3-multiple-client-objs-simultaneous-working
		test45-4-send-receive-big-messages
		test45-5-connack-return-codes
		test45-6-ha-connections
		test45-7-pending-tokens
		test45-8-incomplete-commands-requests
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_WITH_SSL OR PAHO_WITH_LIBRESSL)
	if(PAHO_BUILD_STATIC)
		add_executable(test5-static test5.c)
		target_link_libraries(test5-static paho-mqtt3as-static)

		add_test(
			NAME test5-1-ssl-connection-to-no-SSL-server-static
			COMMAND test5-static "--test_no" "1" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-1-ws-ssl-connection-to-no-SSL-server-static
			COMMAND test5-static "--test_no" "1" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2a-mutual-ssl-auth-certificates-in-place-static
			COMMAND test5-static "--test_no" "2" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2a-ws-mutual-ssl-auth-certificates-in-place-static
			COMMAND test5-static "--test_no" "2" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2b-mutual-ssl-auth-broker-missing-client-cert-static
			COMMAND test5-static "--test_no" "3" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2b-ws-mutual-ssl-auth-broker-missing-client-cert-static
			COMMAND test5-static "--test_no" "3" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2c-mutual-ssl-auth-client-missing-broker-cert-static
			COMMAND test5-static "--test_no" "4" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2c-ws-mutual-ssl-auth-client-missing-broker-cert-static
			COMMAND test5-static "--test_no" "4" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2d-mutual-ssl-auth-client-missing-client-cert-static
			COMMAND test5-static "--test_no" "5" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2d-ws-mutual-ssl-auth-client-missing-client-cert-static
			COMMAND test5-static "--test_no" "5" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-3a-server-auth-server-cert-in-client-store-static
			COMMAND test5-static "--test_no" "6" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-3a-ws-server-auth-server-cert-in-client-store-static
			COMMAND test5-static "--test_no" "6" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-3b-server-auth-client-missing-broker-cert-static
			COMMAND test5-static "--test_no" "7" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-3b-ws-server-auth-client-missing-broker-cert-static
			COMMAND test5-static "--test_no" "7" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-4-accept-invalid-certificates-static
			COMMAND test5-static "--test_no" "8" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-4-ws-accept-invalid-certificates-static
			COMMAND test5-static "--test_no" "8" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-6-multiple-connections-static
			COMMAND test5-static "--test_no" "9" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-6-ws-multiple-connections-static
			COMMAND test5-static "--test_no" "9" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-7-big-messages-static
			COMMAND test5-static "--test_no" "10" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt" 
		)
		
		add_test(
			NAME test5-7-ws-big-messages-static
			COMMAND test5-static "--test_no" "10" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt" 
		)
		
		add_test(
      NAME test5-2e-ssl-with-ha-static
      COMMAND test5-static "--test_no" "14" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"   "${CERTDIR}/client.pem" "--server_key" "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test5-2e-ws-ssl-with-ha-static
      COMMAND test5-static "--test_no" "14" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"    "${CERTDIR}/client.pem" "--server_key" "${CERTDIR}/test-root-ca.crt"
    )
		
		#add_test(
		#	NAME test5-8-psk-ssl-auth-static
		#	COMMAND test5-static "--test_no" "11" "--hostname" ${MQTT_SSL_HOSTNAME}
		#)
		
		if(NOT WIN32)
			# OpenSSL CApath tests rely on Unix-type filesystem - can it work on Windows?
			add_test(
				NAME test5-5-server-verify-with-capath-static
				COMMAND test5-static "--test_no" "12" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--capath"	"${CERTDIR}/capath"
			)
			
			add_test(
				NAME test5-5-ws-server-verify-with-capath-static
				COMMAND test5-static "--test_no" "12" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--capath"	"${CERTDIR}/capath"
			)
			
			add_test(
				NAME test5-6-server-verify-with-capath-static
				COMMAND test5-static "--test_no" "13" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--capath"	"${CERTDIR}/notexist"
			)
			
			add_test(
				NAME test5-6-ws-server-verify-with-capath-static
				COMMAND test5-static "--test_no" "13" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--capath"	"${CERTDIR}/notexist"
			)
			
			set_tests_properties(
				test5-5-server-verify-with-capath-static
				test5-5-ws-server-verify-with-capath-static
				test5-6-server-verify-with-capath-static
				test5-6-ws-server-verify-with-capath-static
				PROPERTIES TIMEOUT 540
			)
		endif()

		set_tests_properties(
			test5-1-ssl-connection-to-no-SSL-server-static
			test5-1-ws-ssl-connection-to-no-SSL-server-static
			test5-2a-mutual-ssl-auth-certificates-in-place-static
			test5-2a-ws-mutual-ssl-auth-certificates-in-place-static
			test5-2b-mutual-ssl-auth-broker-missing-client-cert-static
			test5-2b-ws-mutual-ssl-auth-broker-missing-client-cert-static
			test5-2c-mutual-ssl-auth-client-missing-broker-cert-static
			test5-2c-ws-mutual-ssl-auth-client-missing-broker-cert-static
			test5-2d-mutual-ssl-auth-client-missing-client-cert-static
			test5-2d-ws-mutual-ssl-auth-client-missing-client-cert-static
			test5-2e-ssl-with-ha-static
			test5-2e-ws-ssl-with-ha-static
			test5-3a-server-auth-server-cert-in-client-store-static
			test5-3a-ws-server-auth-server-cert-in-client-store-static
			test5-3b-server-auth-client-missing-broker-cert-static
			test5-3b-ws-server-auth-client-missing-broker-cert-static
			test5-4-accept-invalid-certificates-static
			test5-4-ws-accept-invalid-certificates-static
			test5-6-multiple-connections-static
			test5-6-ws-multiple-connections-static
			test5-7-big-messages-static
			test5-7-ws-big-messages-static
		#	test5-8-psk-ssl-auth-static
			PROPERTIES TIMEOUT 540
		)
	endif()
	
	if(PAHO_BUILD_SHARED)
		add_executable(test5 test5.c)
		target_link_libraries(test5 paho-mqtt3as)

		add_test(
			NAME test5-1-ssl-connection-to-no-SSL-server
			COMMAND test5 "--test_no" "1" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-1-ws-ssl-connection-to-no-SSL-server
			COMMAND test5 "--test_no" "1" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2a-mutual-ssl-auth-certificates-in-place
			COMMAND test5 "--test_no" "2" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2a-ws-mutual-ssl-auth-certificates-in-place
			COMMAND test5 "--test_no" "2" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2b-mutual-ssl-auth-broker-missing-client-cert
			COMMAND test5 "--test_no" "3" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2b-ws-mutual-ssl-auth-broker-missing-client-cert
			COMMAND test5 "--test_no" "3" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2c-mutual-ssl-auth-client-missing-broker-cert
			COMMAND test5 "--test_no" "4" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2c-ws-mutual-ssl-auth-client-missing-broker-cert
			COMMAND test5 "--test_no" "4" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2d-mutual-ssl-auth-client-missing-client-cert
			COMMAND test5 "--test_no" "5" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-2d-ws-mutual-ssl-auth-client-missing-client-cert
			COMMAND test5 "--test_no" "5" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-3a-server-auth-server-cert-in-client-store
			COMMAND test5 "--test_no" "6" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-3a-ws-server-auth-server-cert-in-client-store
			COMMAND test5 "--test_no" "6" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-3b-server-auth-client-missing-broker-cert
			COMMAND test5 "--test_no" "7" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-3b-ws-server-auth-client-missing-broker-cert
			COMMAND test5 "--test_no" "7" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-4-accept-invalid-certificates
			COMMAND test5 "--test_no" "8" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-4-ws-accept-invalid-certificates
			COMMAND test5 "--test_no" "8" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-6-multiple-connections
			COMMAND test5 "--test_no" "9" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-6-ws-multiple-connections
			COMMAND test5 "--test_no" "9" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt"
		)
		
		add_test(
			NAME test5-7-big-messages
			COMMAND test5 "--test_no" "10" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt" 
		)
		
		add_test(
			NAME test5-7-ws-big-messages
			COMMAND test5 "--test_no" "10" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--server_key"	"${CERTDIR}/test-root-ca.crt" 
		)
		
    add_test(
      NAME test5-2e-ssl-with-ha
      COMMAND test5 "--test_no" "14" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"   "${CERTDIR}/client.pem" "--server_key" "${CERTDIR}/test-root-ca.crt"
    )
        
    add_test(
      NAME test5-2e-ws-ssl-with-ha
      COMMAND test5 "--test_no" "14" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"    "${CERTDIR}/client.pem" "--server_key" "${CERTDIR}/test-root-ca.crt"
    )

		#add_test(
		#	NAME test5-8-psk-ssl-auth
		#	COMMAND test5 "--test_no" "11" "--hostname" ${MQTT_SSL_HOSTNAME}
		#)

		if(NOT WIN32)
			# OpenSSL CApath tests rely on Unix-type filesystem - can it work on Windows?
			add_test(
				NAME test5-5-server-verify-with-capath
				COMMAND test5 "--test_no" "12" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--capath"	"${CERTDIR}/capath"
			)
			
			add_test(
				NAME test5-5-ws-server-verify-with-capath
				COMMAND test5 "--test_no" "12" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--capath"	"${CERTDIR}/capath"
			)
			
			add_test(
				NAME test5-6-server-verify-with-capath
				COMMAND test5 "--test_no" "13" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--capath"	"${CERTDIR}/notexist"
			)
			
			add_test(
				NAME test5-6-ws-server-verify-with-capath
				COMMAND test5 "--test_no" "13" "--ws" "--hostname" ${MQTT_SSL_HOSTNAME} "--client_key"	 "${CERTDIR}/client.pem" "--capath"	"${CERTDIR}/notexist"
			)
			
			set_tests_properties(
				test5-5-server-verify-with-capath
				test5-5-ws-server-verify-with-capath
				test5-6-server-verify-with-capath
				test5-6-ws-server-verify-with-capath
				PROPERTIES TIMEOUT 540
			)
		ENDif()
	
		set_tests_properties(
			test5-1-ssl-connection-to-no-SSL-server
			test5-1-ws-ssl-connection-to-no-SSL-server
			test5-2a-mutual-ssl-auth-certificates-in-place
			test5-2a-ws-mutual-ssl-auth-certificates-in-place
			test5-2b-mutual-ssl-auth-broker-missing-client-cert
			test5-2b-ws-mutual-ssl-auth-broker-missing-client-cert
			test5-2c-mutual-ssl-auth-client-missing-broker-cert
			test5-2c-ws-mutual-ssl-auth-client-missing-broker-cert
			test5-2d-mutual-ssl-auth-client-missing-client-cert
			test5-2d-ws-mutual-ssl-auth-client-missing-client-cert
			test5-2e-ssl-with-ha
			test5-2e-ws-ssl-with-ha
			test5-3a-server-auth-server-cert-in-client-store
			test5-3a-ws-server-auth-server-cert-in-client-store
			test5-3b-server-auth-client-missing-broker-cert
			test5-3b-ws-server-auth-client-missing-broker-cert
			test5-4-accept-invalid-certificates
			test5-4-ws-accept-invalid-certificates
			test5-6-multiple-connections
			test5-6-ws-multiple-connections
			test5-7-big-messages
			test5-7-ws-big-messages
		#	test5-8-psk-ssl-auth
			PROPERTIES TIMEOUT 540
		)
	
	ENDIF()

	# Issue 1627: SSL_connect errors, injected by replacing the OpenSSL functions in the test
	# program. That works for the static library, and on Linux for the shared library too,
	# but not for the shared library on macOS, nor on Windows.
	if(NOT WIN32)
		set(ISSUE1627_ARGS "--hostname" ${MQTT_SSL_HOSTNAME} "--server_key" "${CERTDIR}/test-root-ca.crt")

		if(PAHO_BUILD_STATIC)
			add_executable(test_issue1627-static test_issue1627.c)
			target_link_libraries(test_issue1627-static paho-mqtt3as-static ${LIBS_SYSTEM})

			add_test(
				NAME test_issue1627-1-want-write-continues-static
				COMMAND "test_issue1627-static" "--test_no" "1" ${ISSUE1627_ARGS}
			)

			add_test(
				NAME test_issue1627-2-error-after-want-write-fails-static
				COMMAND "test_issue1627-static" "--test_no" "2" ${ISSUE1627_ARGS}
			)

			add_test(
				NAME test_issue1627-3-error-fails-static
				COMMAND "test_issue1627-static" "--test_no" "3" ${ISSUE1627_ARGS}
			)

			set_tests_properties(
				test_issue1627-1-want-write-continues-static
				test_issue1627-2-error-after-want-write-fails-static
				test_issue1627-3-error-fails-static
				PROPERTIES TIMEOUT 60
			)
		endif()

		if(PAHO_BUILD_STATIC)
			add_executable(test_issue1627sync-static test_issue1627.c)
			target_link_libraries(test_issue1627sync-static paho-mqtt3cs-static ${LIBS_SYSTEM})
			target_compile_definitions(test_issue1627sync-static PRIVATE TEST_SYNC)

			add_test(
				NAME test_issue1627-sync-1-want-write-continues-static
				COMMAND "test_issue1627sync-static" "--test_no" "1" ${ISSUE1627_ARGS}
			)

			add_test(
				NAME test_issue1627-sync-2-error-after-want-write-fails-static
				COMMAND "test_issue1627sync-static" "--test_no" "2" ${ISSUE1627_ARGS}
			)

			add_test(
				NAME test_issue1627-sync-3-error-fails-static
				COMMAND "test_issue1627sync-static" "--test_no" "3" ${ISSUE1627_ARGS}
			)

			set_tests_properties(
				test_issue1627-sync-1-want-write-continues-static
				test_issue1627-sync-2-error-after-want-write-fails-static
				test_issue1627-sync-3-error-fails-static
				PROPERTIES TIMEOUT 60
			)
		endif()

		if(PAHO_BUILD_SHARED AND NOT APPLE)
			add_executable(test_issue1627 test_issue1627.c)
			target_link_libraries(test_issue1627 paho-mqtt3as ${LIBS_SYSTEM})

			add_test(
				NAME test_issue1627-1-want-write-continues
				COMMAND "test_issue1627" "--test_no" "1" ${ISSUE1627_ARGS}
			)

			add_test(
				NAME test_issue1627-2-error-after-want-write-fails
				COMMAND "test_issue1627" "--test_no" "2" ${ISSUE1627_ARGS}
			)

			add_test(
				NAME test_issue1627-3-error-fails
				COMMAND "test_issue1627" "--test_no" "3" ${ISSUE1627_ARGS}
			)

			set_tests_properties(
				test_issue1627-1-want-write-continues
				test_issue1627-2-error-after-want-write-fails
				test_issue1627-3-error-fails
				PROPERTIES TIMEOUT 60
			)
		endif()

		if(PAHO_BUILD_SHARED AND NOT APPLE)
			add_executable(test_issue1627sync test_issue1627.c)
			target_link_libraries(test_issue1627sync paho-mqtt3cs ${LIBS_SYSTEM})
			target_compile_definitions(test_issue1627sync PRIVATE TEST_SYNC)

			add_test(
				NAME test_issue1627-sync-1-want-write-continues
				COMMAND "test_issue1627sync" "--test_no" "1" ${ISSUE1627_ARGS}
			)

			add_test(
				NAME test_issue1627-sync-2-error-after-want-write-fails
				COMMAND "test_issue1627sync" "--test_no" "2" ${ISSUE1627_ARGS}
			)

			add_test(
				NAME test_issue1627-sync-3-error-fails
				COMMAND "test_issue1627sync" "--test_no" "3" ${ISSUE1627_ARGS}
			)

			set_tests_properties(
				test_issue1627-sync-1-want-write-continues
				test_issue1627-sync-2-error-after-want-write-fails
				test_issue1627-sync-3-error-fails
				PROPERTIES TIMEOUT 60
			)
		endif()
	endif()
ENDIF()


if(PAHO_BUILD_STATIC)
	add_executable(test6-static test6.c)
	target_link_libraries(test6-static paho-mqtt3a-static)
	
	add_test(
		NAME test6-restart-recovery-static
		COMMAND test6-static "--connection" ${MQTT_TEST_BROKER}
	)
	
	set_tests_properties(
		test6-restart-recovery-static
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test6 test6.c)
	target_link_libraries(test6 paho-mqtt3a)

	add_test(
		NAME test6-restart-recovery
		COMMAND test6 "--connection" ${MQTT_TEST_BROKER}
	)
	
	set_tests_properties(
		test6-restart-recovery
		PROPERTIES TIMEOUT 540
	)
endif()


if(PAHO_BUILD_STATIC)
	add_executable(test8-static test8.c)
	target_link_libraries(test8-static paho-mqtt3a-static)
	
	add_test(
		NAME test8-1-basic-connect-subscribe-receive-static
		COMMAND test8-static "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-2-connect-timeout-static
		COMMAND test8-static "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-3-multiple-client-objects-simultaneous-working-static
		COMMAND test8-static "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-4-send-receive-big-messages-static
		COMMAND test8-static "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--size" "500000"
	)
	
	add_test(
		NAME test8-5a-all-ha-connections-out-of-service-static
		COMMAND test8-static "--test_no" "5" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-5b-all-ha-connections-out-of-service-except-the-last-one-static
		COMMAND test8-static "--test_no" "6" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-5c-all-ha-connections-out-of-service-except-the-first-one-static
		COMMAND test8-static "--test_no" "7" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-6-blocked-acks-static
		COMMAND test8-static "--test_no" "8" "--connection" ${MQTT_TEST_BROKER} "--size" "500000" 
	)
	
	set_tests_properties(
		test8-1-basic-connect-subscribe-receive-static
		test8-2-connect-timeout-static
		test8-3-multiple-client-objects-simultaneous-working-static
		test8-4-send-receive-big-messages-static
		test8-5a-all-ha-connections-out-of-service-static
		test8-5b-all-ha-connections-out-of-service-except-the-last-one-static
		test8-5c-all-ha-connections-out-of-service-except-the-first-one-static
		test8-6-blocked-acks-static
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test8 test8.c)
	target_link_libraries(test8 paho-mqtt3a)

	add_test(
		NAME test8-1-basic-connect-subscribe-receive
		COMMAND test8 "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-2-connect-timeout
		COMMAND test8 "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-3-multiple-client-objects-simultaneous-working
		COMMAND test8 "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-4-send-receive-big-messages
		COMMAND test8 "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--size" "500000"
	)
	
	add_test(
		NAME test8-5a-all-ha-connections-out-of-service
		COMMAND test8 "--test_no" "5" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-5b-all-ha-connections-out-of-service-except-the-last-one
		COMMAND test8 "--test_no" "6" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-5c-all-ha-connections-out-of-service-except-the-first-one
		COMMAND test8 "--test_no" "7" "--connection" ${MQTT_TEST_BROKER}
	)
	
	add_test(
		NAME test8-6-blocked-acks
		COMMAND test8 "--test_no" "8" "--connection" ${MQTT_TEST_BROKER} "--size" "500000" 
	)
	
	set_tests_properties(
		test8-1-basic-connect-subscribe-receive
		test8-2-connect-timeout
		test8-3-multiple-client-objects-simultaneous-working
		test8-4-send-receive-big-messages
		test8-5a-all-ha-connections-out-of-service
		test8-5b-all-ha-connections-out-of-service-except-the-last-one
		test8-5c-all-ha-connections-out-of-service-except-the-first-one
		test8-6-blocked-acks
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test9-static test9.c)
	target_link_libraries(test9-static paho-mqtt3a-static)
	
  add_test(
    NAME test9-1-offline-buffering-send-disconnected-static
		COMMAND test9-static "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test9-2-offline-buffering-send-disconnected-serverURIs-static
		COMMAND test9-static "--test_no" "2" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test9-3-offline-buffering-auto-reconnect-static
		COMMAND test9-static "--test_no" "3" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test9-4-offline-buffering-auto-reconnect-serverURIs-static
		COMMAND test9-static "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test9-5-offline-buffering-max-buffered-static
		COMMAND test9-static "--test_no" "5" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test9-6-offline-buffering-max-buffered-binary-will-static
		COMMAND test9-static "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
  add_test(
    NAME test9-8-offline-buffering-before-connect-static
    COMMAND test9-static "--test_no" "8" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
  )
      
  add_test(
    NAME test9-10-offline-buffering-delete-oldest-messages-static
    COMMAND test9-static "--test_no" "10" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
  )
	
  set_tests_properties(
		test9-1-offline-buffering-send-disconnected-static
    test9-2-offline-buffering-send-disconnected-serverURIs-static
		test9-3-offline-buffering-auto-reconnect-static
		test9-4-offline-buffering-auto-reconnect-serverURIs-static
		test9-5-offline-buffering-max-buffered-static
		test9-6-offline-buffering-max-buffered-binary-will-static
		test9-8-offline-buffering-before-connect-static
		test9-10-offline-buffering-delete-oldest-messages-static
		PROPERTIES TIMEOUT 540
	)
	
	 add_test(
        NAME test9-1ws-offline-buffering-send-disconnected-static
        COMMAND test9-static "--test_no" "1" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test9-2ws-offline-buffering-send-disconnected-serverURIs-static
        COMMAND test9-static "--test_no" "2" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY} 
    )
    
    add_test(
        NAME test9-3ws-offline-buffering-auto-reconnect-static
        COMMAND test9-static "--test_no" "3" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test9-4ws-offline-buffering-auto-reconnect-serverURIs-static
        COMMAND test9-static "--test_no" "4" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test9-5ws-offline-buffering-max-buffered-static
        COMMAND test9-static "--test_no" "5" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test9-6ws-offline-buffering-max-buffered-binary-will-static
        COMMAND test9-static "--test_no" "6" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test9-8ws-offline-buffering-before-connect-static
        COMMAND test9-static "--test_no" "8" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test9-10ws-offline-buffering-delete-oldest-messages-static
        COMMAND test9-static "--test_no" "10" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    set_tests_properties(
        test9-1ws-offline-buffering-send-disconnected-static
        test9-2ws-offline-buffering-send-disconnected-serverURIs-static
        test9-3ws-offline-buffering-auto-reconnect-static
        test9-4ws-offline-buffering-auto-reconnect-serverURIs-static
        test9-5ws-offline-buffering-max-buffered-static
        test9-6ws-offline-buffering-max-buffered-binary-will-static
        test9-8ws-offline-buffering-before-connect-static
        test9-10ws-offline-buffering-delete-oldest-messages-static
        PROPERTIES TIMEOUT 540
    )
endif()
	
if(PAHO_BUILD_SHARED)
	add_executable(test9 test9.c)
	target_link_libraries(test9 paho-mqtt3a)

	add_test(
		NAME test9-1-offline-buffering-send-disconnected
		COMMAND test9 "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test9-2-offline-buffering-send-disconnected-serverURIs
		COMMAND test9 "--test_no" "2" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test9-3-offline-buffering-auto-reconnect
		COMMAND test9 "--test_no" "3" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test9-4-offline-buffering-auto-reconnect-serverURIs
		COMMAND test9 "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test9-5-offline-buffering-max-buffered
		COMMAND test9 "--test_no" "5" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test9-6-offline-buffering-max-buffered-binary-will
		COMMAND test9 "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
        NAME test9-8-offline-buffering-before-connect
        COMMAND test9 "--test_no" "8" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
    )
    
    add_test(
        NAME test9-10-offline-buffering-delete-oldest-messages
        COMMAND test9 "--test_no" "10" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
    )
	
	set_tests_properties(
		test9-1-offline-buffering-send-disconnected
		test9-2-offline-buffering-send-disconnected-serverURIs
		test9-3-offline-buffering-auto-reconnect
		test9-4-offline-buffering-auto-reconnect-serverURIs
		test9-5-offline-buffering-max-buffered
		test9-6-offline-buffering-max-buffered-binary-will
		test9-8-offline-buffering-before-connect
		test9-10-offline-buffering-delete-oldest-messages
		PROPERTIES TIMEOUT 540
	)
	
	add_test(
    NAME test9-1-ws-offline-buffering-send-disconnected
    COMMAND test9 "--test_no" "1" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )

  add_test(
    NAME test9-2-ws-offline-buffering-send-disconnected-serverURIs
    COMMAND test9 "--test_no" "2" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  add_test(
    NAME test9-3-ws-offline-buffering-auto-reconnect
    COMMAND test9 "--test_no" "3" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  add_test(
    NAME test9-4-ws-offline-buffering-auto-reconnect-serverURIs
    COMMAND test9 "--test_no" "4" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  add_test(
    NAME test9-5-ws-offline-buffering-max-buffered
    COMMAND test9 "--test_no" "5" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )

  add_test(
    NAME test9-6-ws-offline-buffering-max-buffered-binary-will
    COMMAND test9 "--test_no" "6" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  add_test(
    NAME test9-8-ws-offline-buffering-before-connect
    COMMAND test9 "--test_no" "8" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  add_test(
    NAME test9-10-ws-offline-buffering-delete-oldest-messages
    COMMAND test9 "--test_no" "10" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
  )
    
  set_tests_properties(
    test9-1-ws-offline-buffering-send-disconnected
    test9-2-ws-offline-buffering-send-disconnected-serverURIs
    test9-3-ws-offline-buffering-auto-reconnect
    test9-4-ws-offline-buffering-auto-reconnect-serverURIs
    test9-5-ws-offline-buffering-max-buffered
    test9-6-ws-offline-buffering-max-buffered-binary-will
    test9-8-ws-offline-buffering-before-connect
    test9-10-ws-offline-buffering-delete-oldest-messages
    PROPERTIES TIMEOUT 540
  )
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test95-static test95.c)
	target_link_libraries(test95-static paho-mqtt3a-static)
	
	add_test(
		NAME test95-1-offline-buffering-send-disconnected-static
		COMMAND test95-static "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test95-2-offline-buffering-send-disconnected-serverURIs-static
		COMMAND test95-static "--test_no" "2" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test95-3-offline-buffering-auto-reconnect-static
		COMMAND test95-static "--test_no" "3" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test95-4-offline-buffering-auto-reconnect-serverURIs-static
		COMMAND test95-static "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test95-5-offline-buffering-max-buffered-static
		COMMAND test95-static "--test_no" "5" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test95-6-offline-buffering-max-buffered-binary-will-static
		COMMAND test95-static "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	set_tests_properties(
		test95-1-offline-buffering-send-disconnected-static
		test95-2-offline-buffering-send-disconnected-serverURIs-static
		test95-3-offline-buffering-auto-reconnect-static
		test95-4-offline-buffering-auto-reconnect-serverURIs-static
		test95-5-offline-buffering-max-buffered-static
		test95-6-offline-buffering-max-buffered-binary-will-static
		PROPERTIES TIMEOUT 540
	)
	
	add_test(
        NAME test95-1ws-offline-buffering-send-disconnected-static
        COMMAND test95-static "--test_no" "1" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test95-2ws-offline-buffering-send-disconnected-serverURIs-static
        COMMAND test95-static "--test_no" "2" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test95-3ws-offline-buffering-auto-reconnect-static
        COMMAND test95-static "--test_no" "3" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test95-4ws-offline-buffering-auto-reconnect-serverURIs-static
        COMMAND test95-static "--test_no" "4" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test95-5ws-offline-buffering-max-buffered-static
        COMMAND test95-static "--test_no" "5" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test95-6ws-offline-buffering-max-buffered-binary-will-static
        COMMAND test95-static "--test_no" "6" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    set_tests_properties(
        test95-1ws-offline-buffering-send-disconnected-static
        test95-2ws-offline-buffering-send-disconnected-serverURIs-static
        test95-3ws-offline-buffering-auto-reconnect-static
        test95-4ws-offline-buffering-auto-reconnect-serverURIs-static
        test95-5ws-offline-buffering-max-buffered-static
        test95-6ws-offline-buffering-max-buffered-binary-will-static
        PROPERTIES TIMEOUT 540
    )
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test95 test95.c)
	target_link_libraries(test95 paho-mqtt3a)

	add_test(
		NAME test95-1-offline-buffering-send-disconnected
		COMMAND test95 "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test95-2-offline-buffering-send-disconnected-serverURIs
		COMMAND test95 "--test_no" "2" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test95-3-offline-buffering-auto-reconnect
		COMMAND test95 "--test_no" "3" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test95-4-offline-buffering-auto-reconnect-serverURIs
		COMMAND test95 "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test95-5-offline-buffering-max-buffered
		COMMAND test95 "--test_no" "5" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test95-6-offline-buffering-max-buffered-binary-will
		COMMAND test95 "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	set_tests_properties(
		test95-1-offline-buffering-send-disconnected
		test95-2-offline-buffering-send-disconnected-serverURIs
		test95-3-offline-buffering-auto-reconnect
		test95-4-offline-buffering-auto-reconnect-serverURIs
		test95-5-offline-buffering-max-buffered
		test95-6-offline-buffering-max-buffered-binary-will
		PROPERTIES TIMEOUT 540
	)
	
	add_test(
        NAME test95-1ws-offline-buffering-send-disconnected
        COMMAND test95 "--test_no" "1" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test95-2ws-offline-buffering-send-disconnected-serverURIs
        COMMAND test95 "--test_no" "2" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test95-3ws-offline-buffering-auto-reconnect
        COMMAND test95 "--test_no" "3" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test95-4ws-offline-buffering-auto-reconnect-serverURIs
        COMMAND test95 "--test_no" "4" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test95-5ws-offline-buffering-max-buffered
        COMMAND test95 "--test_no" "5" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
    
    add_test(
        NAME test95-6ws-offline-buffering-max-buffered-binary-will
        COMMAND test95 "--test_no" "6" "--connection" ${MQTT_WS_TEST_BROKER} "--proxy_connection" ${MQTT_WS_TEST_PROXY}
    )
       
    set_tests_properties(
        test95-1ws-offline-buffering-send-disconnected
        test95-2ws-offline-buffering-send-disconnected-serverURIs
        test95-3ws-offline-buffering-auto-reconnect
        test95-4ws-offline-buffering-auto-reconnect-serverURIs
        test95-5ws-offline-buffering-max-buffered
        test95-6ws-offline-buffering-max-buffered-binary-will
        PROPERTIES TIMEOUT 540
    )
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test10-static test10.c)
	target_link_libraries(test10-static paho-mqtt3c-static)
	
	add_test(
		NAME test10-1-client_topic_aliases-static
		COMMAND "test10-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-2-server_topic_aliases-static
		COMMAND "test10-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-3-subscription_ids-static
		COMMAND "test10-static" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-4-flow_control-static
		COMMAND "test10-static" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-5-error_handling-static
		COMMAND "test10-static" "--test_no" "5" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-6-qos_1_2_errors-static
		COMMAND "test10-static" "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-7-request_response-static
		COMMAND "test10-static" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-8-subscribe_options-static
		COMMAND "test10-static" "--test_no" "8" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-9-shared_subscriptions-static
		COMMAND "test10-static" "--test_no" "9" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	set_tests_properties(
		test10-1-client_topic_aliases-static
		test10-2-server_topic_aliases-static
		test10-3-subscription_ids-static
		test10-4-flow_control-static
		test10-5-error_handling-static
		test10-6-qos_1_2_errors-static
		test10-7-request_response-static
		test10-8-subscribe_options-static
		test10-9-shared_subscriptions-static
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test10 test10.c)
	target_link_libraries(test10 paho-mqtt3c)

	add_test(
		NAME test10-1-client_topic_aliases
		COMMAND "test10" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-2-server_topic_aliases
		COMMAND "test10" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-3-subscription_ids
		COMMAND "test10" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-4-flow_control
		COMMAND "test10" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-5-error_handling
		COMMAND "test10" "--test_no" "5" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-6-qos_1_2_errors
		COMMAND "test10" "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-7-request_response
		COMMAND "test10" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-8-subscribe_options
		COMMAND "test10" "--test_no" "8" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test10-9-shared_subscriptions
		COMMAND "test10" "--test_no" "9" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	set_tests_properties(
		test10-1-client_topic_aliases
		test10-2-server_topic_aliases
		test10-3-subscription_ids
		test10-4-flow_control
		test10-5-error_handling
		test10-6-qos_1_2_errors
		test10-7-request_response
		test10-8-subscribe_options
		test10-9-shared_subscriptions
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test11-static test11.c)
	target_link_libraries(test11-static paho-mqtt3a-static)
	
	add_test(
		NAME test11-1-client_topic_aliases-static
		COMMAND "test11-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-2-server_topic_aliases-static
		COMMAND "test11-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-3-subscription_ids-static
		COMMAND "test11-static" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-4-flow_control-static
		COMMAND "test11-static" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-5-error_handling-static
		COMMAND "test11-static" "--test_no" "5" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-6-qos_1_2_errors-static
		COMMAND "test11-static" "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-7-request_response-static
		COMMAND "test11-static" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-8-subscribe_options-static
		COMMAND "test11-static" "--test_no" "8" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-9-shared_subscriptions-static
		COMMAND "test11-static" "--test_no" "9" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-10-server_disconnect-static
		COMMAND "test11-static" "--test_no" "10" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-11-server_disconnect_no_disconnected-static
		COMMAND "test11-static" "--test_no" "11" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-12-server_disconnect_auto_reconnect-static
		COMMAND "test11-static" "--test_no" "12" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	set_tests_properties(
		test11-1-client_topic_aliases-static
		test11-2-server_topic_aliases-static
		test11-3-subscription_ids-static
		test11-4-flow_control-static
		test11-5-error_handling-static
		test11-6-qos_1_2_errors-static
		test11-7-request_response-static
		test11-8-subscribe_options-static
		test11-9-shared_subscriptions-static
		test11-10-server_disconnect-static
		test11-11-server_disconnect_no_disconnected-static
		test11-12-server_disconnect_auto_reconnect-static
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test11 test11.c)
	target_link_libraries(test11 paho-mqtt3a)

	add_test(
		NAME test11-1-client_topic_aliases
		COMMAND "test11" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-2-server_topic_aliases
		COMMAND "test11" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-3-subscription_ids
		COMMAND "test11" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-4-flow_control
		COMMAND "test11" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-5-error_handling
		COMMAND "test11" "--test_no" "5" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-6-qos_1_2_errors
		COMMAND "test11" "--test_no" "6" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-7-request_response
		COMMAND "test11" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-8-subscribe_options
		COMMAND "test11" "--test_no" "8" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-9-shared_subscriptions
		COMMAND "test11" "--test_no" "9" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-10-server_disconnect
		COMMAND "test11" "--test_no" "10" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-11-server_disconnect_no_disconnected
		COMMAND "test11" "--test_no" "11" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	add_test(
		NAME test11-12-server_disconnect_auto_reconnect
		COMMAND "test11" "--test_no" "12" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	set_tests_properties(
		test11-1-client_topic_aliases
		test11-2-server_topic_aliases
		test11-3-subscription_ids
		test11-4-flow_control
		test11-5-error_handling
		test11-6-qos_1_2_errors
		test11-7-request_response
		test11-8-subscribe_options
		test11-9-shared_subscriptions
		test11-10-server_disconnect
		test11-11-server_disconnect_no_disconnected
		test11-12-server_disconnect_auto_reconnect
		PROPERTIES TIMEOUT 540
	)
endif()

if(NOT PAHO_HIGH_PERFORMANCE)
  if(PAHO_BUILD_STATIC)
    add_executable(test_issue373-static test_issue373.c)
    target_link_libraries(test_issue373-static paho-mqtt3a-static)
  endif()

  if(PAHO_BUILD_SHARED)
    add_executable(test_issue373 test_issue373.c)
    target_link_libraries(test_issue373 paho-mqtt3a)
  endif()
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test_issue1355-static test_issue1355.c)
	target_link_libraries(test_issue1355-static paho-mqtt3a-static)

	add_test(
		NAME test_issue1355-1-qos2_maxinflight1_back_to_back-static
		COMMAND "test_issue1355-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1355 test_issue1355.c)
	target_link_libraries(test_issue1355 paho-mqtt3a)

	add_test(
		NAME test_issue1355-1-qos2_maxinflight1_back_to_back
		COMMAND "test_issue1355" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
endif()


if(PAHO_BUILD_STATIC)
	add_executable(test_issue1700-static test_issue1700.c)
	target_link_libraries(test_issue1700-static paho-mqtt3a-static)

	add_test(
		NAME test_issue1700-1-tcp_connect_pending_cpu_and_logs-static
		COMMAND "test_issue1700-static" "--test_no" "1"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1700 test_issue1700.c)
	target_link_libraries(test_issue1700 paho-mqtt3a)

	add_test(
		NAME test_issue1700-1-tcp_connect_pending_cpu_and_logs
		COMMAND "test_issue1700" "--test_no" "1"
	)
endif()


if(PAHO_BUILD_STATIC)
	add_executable(test_issue1705-static test_issue1705.c)
	target_link_libraries(test_issue1705-static paho-mqtt3c-static)

	add_executable(test_issue1705a-static test_issue1705.c)
	target_compile_definitions(test_issue1705a-static PRIVATE ASYNC)
	target_link_libraries(test_issue1705a-static paho-mqtt3a-static)

	add_test(
		NAME test_issue1705-1-sync-create-connect-destroy-fd-leak-static
		COMMAND "test_issue1705-static" "--test_no" "1"
	)
	add_test(
		NAME test_issue1705-2-sync-create-destroy-fd-leak-static
		COMMAND "test_issue1705-static" "--test_no" "2"
	)
	add_test(
		NAME test_issue1705a-1-async-create-connect-destroy-fd-leak-static
		COMMAND "test_issue1705a-static" "--test_no" "1"
	)
	add_test(
		NAME test_issue1705a-2-async-create-destroy-fd-leak-static
		COMMAND "test_issue1705a-static" "--test_no" "2"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1705 test_issue1705.c)
	target_link_libraries(test_issue1705 paho-mqtt3c)

	add_executable(test_issue1705a test_issue1705.c)
	target_compile_definitions(test_issue1705a PRIVATE ASYNC)
	target_link_libraries(test_issue1705a paho-mqtt3a)

	add_test(
		NAME test_issue1705-1-sync-create-connect-destroy-fd-leak
		COMMAND "test_issue1705" "--test_no" "1"
	)
	add_test(
		NAME test_issue1705-2-sync-create-destroy-fd-leak
		COMMAND "test_issue1705" "--test_no" "2"
	)
	add_test(
		NAME test_issue1705a-1-async-create-connect-destroy-fd-leak
		COMMAND "test_issue1705a" "--test_no" "1"
	)
	add_test(
		NAME test_issue1705a-2-async-create-destroy-fd-leak
		COMMAND "test_issue1705a" "--test_no" "2"
	)
endif()


# clearing the default file persistence store
if(PAHO_BUILD_STATIC)
	add_executable(test_persistence_clear-static test_persistence_clear.c)
	target_link_libraries(test_persistence_clear-static paho-mqtt3c-static ${LIBS_SYSTEM})

	add_test(
		NAME test_persistence_clear-1-clear-store-not-cwd-static
		COMMAND "test_persistence_clear-static" "--test_no" "1"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_persistence_clear test_persistence_clear.c)
	target_link_libraries(test_persistence_clear paho-mqtt3c ${LIBS_SYSTEM})

	add_test(
		NAME test_persistence_clear-1-clear-store-not-cwd
		COMMAND "test_persistence_clear" "--test_no" "1"
	)
endif()


if(PAHO_BUILD_STATIC)
	add_executable(test_sync_session_present-static test_sync_session_present.c)
	target_link_libraries(test_sync_session_present-static paho-mqtt3c-static)
	
	add_test(
		NAME test_sync_session_present-1-client_session_present_after_reconnect-static
		COMMAND "test_sync_session_present-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	set_tests_properties(
		test_sync_session_present-1-client_session_present_after_reconnect-static
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_sync_session_present test_sync_session_present.c)
	target_link_libraries(test_sync_session_present paho-mqtt3c)

	add_test(
		NAME test_sync_session_present-1-client_session_present_after_reconnect
		COMMAND "test_sync_session_present" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER} "--proxy_connection" ${MQTT_TEST_PROXY}
	)
	
	set_tests_properties(
		test_sync_session_present-1-client_session_present_after_reconnect
		PROPERTIES TIMEOUT 540
	)
endif()

if(PAHO_BUILD_STATIC)
  add_executable(test_connect_destroy-static test_connect_destroy.c)
  target_link_libraries(test_connect_destroy-static paho-mqtt3c-static)

  add_test(
    NAME test_connect_destroy-1-execute-destroy-during-connect-static
    COMMAND "test_connect_destroy-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
  )
    
  set_tests_properties(
    test_connect_destroy-1-execute-destroy-during-connect-static
    PROPERTIES TIMEOUT 540
  )
endif()


if(PAHO_BUILD_SHARED)
  add_executable(test_connect_destroy test_connect_destroy.c)    
  target_link_libraries(test_connect_destroy paho-mqtt3c)

  add_test(
    NAME test_connect_destroy-1-execute-destroy-during-connect
    COMMAND "test_connect_destroy" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
  )

  set_tests_properties(
    test_connect_destroy-1-execute-destroy-during-connect
    PROPERTIES TIMEOUT 540
  )
endif()


# White-box unit tests for internal modules (Base64, Tree, Proxy parsing, MQTTProperties, utf-8)
# that don't need a broker connection, so link directly against the static library to reach
# internal symbols not exposed by the public MQTTClient/MQTTAsync headers.
if(PAHO_BUILD_STATIC)
  add_executable(test_unit_coverage test_unit_coverage.c)
  target_link_libraries(test_unit_coverage paho-mqtt3a-static)

  add_test(
    NAME test_unit_coverage
    COMMAND "test_unit_coverage"
  )
endif()


# Black-box tests, using only the public MQTTClient API, that exercise specific
# MQTT 3.1.1/5.0 conformance-statement log lines in the paho.mqtt.testing broker
# that aren't otherwise reached by the rest of the test suite.
if(PAHO_BUILD_STATIC)
  add_executable(test_conformance-static test_conformance.c)
  target_link_libraries(test_conformance-static paho-mqtt3c-static)

  add_test(NAME test_conformance-1-subscribe_empty-static
    COMMAND "test_conformance-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-2-keepalive_ping-static
    COMMAND "test_conformance-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-3-server_keepalive_override-static
    COMMAND "test_conformance-static" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-4-zero_length_clientid-static
    COMMAND "test_conformance-static" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-5-duplicate_clientid-static
    COMMAND "test_conformance-static" "--test_no" "5" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-6-zero_byte_retained_delete-static
    COMMAND "test_conformance-static" "--test_no" "6" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-7-unsubscribe_no_match-static
    COMMAND "test_conformance-static" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-8-retained_flag_live_publish-static
    COMMAND "test_conformance-static" "--test_no" "8" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-9-password_without_username-static
    COMMAND "test_conformance-static" "--test_no" "9" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-10-user_property_order-static
    COMMAND "test_conformance-static" "--test_no" "10" "--connection" ${MQTT_TEST_BROKER})

  set_tests_properties(
    test_conformance-1-subscribe_empty-static
    test_conformance-2-keepalive_ping-static
    test_conformance-3-server_keepalive_override-static
    test_conformance-4-zero_length_clientid-static
    test_conformance-5-duplicate_clientid-static
    test_conformance-6-zero_byte_retained_delete-static
    test_conformance-7-unsubscribe_no_match-static
    test_conformance-8-retained_flag_live_publish-static
    test_conformance-9-password_without_username-static
    test_conformance-10-user_property_order-static
    PROPERTIES TIMEOUT 60
  )
endif()

if(PAHO_BUILD_SHARED)
  add_executable(test_conformance test_conformance.c)
  target_link_libraries(test_conformance paho-mqtt3c)

  add_test(NAME test_conformance-1-subscribe_empty
    COMMAND "test_conformance" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-2-keepalive_ping
    COMMAND "test_conformance" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-3-server_keepalive_override
    COMMAND "test_conformance" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-4-zero_length_clientid
    COMMAND "test_conformance" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-5-duplicate_clientid
    COMMAND "test_conformance" "--test_no" "5" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-6-zero_byte_retained_delete
    COMMAND "test_conformance" "--test_no" "6" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-7-unsubscribe_no_match
    COMMAND "test_conformance" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-8-retained_flag_live_publish
    COMMAND "test_conformance" "--test_no" "8" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-9-password_without_username
    COMMAND "test_conformance" "--test_no" "9" "--connection" ${MQTT_TEST_BROKER})
  add_test(NAME test_conformance-10-user_property_order
    COMMAND "test_conformance" "--test_no" "10" "--connection" ${MQTT_TEST_BROKER})

  set_tests_properties(
    test_conformance-1-subscribe_empty
    test_conformance-2-keepalive_ping
    test_conformance-3-server_keepalive_override
    test_conformance-4-zero_length_clientid
    test_conformance-5-duplicate_clientid
    test_conformance-6-zero_byte_retained_delete
    test_conformance-7-unsubscribe_no_match
    test_conformance-8-retained_flag_live_publish
    test_conformance-9-password_without_username
    test_conformance-10-user_property_order
    PROPERTIES TIMEOUT 60
  )
endif()


if(PAHO_BUILD_STATIC)
	add_executable(test_issue1592-static test_issue1592.c)
	target_link_libraries(test_issue1592-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1592-1-publish-not-corrupted-after-write-error-static
		COMMAND "test_issue1592-static" "--test_no" "1"
	)
	add_test(
		NAME test_issue1592-2-no-double-free-after-write-error-cleansession-static
		COMMAND "test_issue1592-static" "--test_no" "2"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1592 test_issue1592.c)
	target_link_libraries(test_issue1592 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1592-1-publish-not-corrupted-after-write-error
		COMMAND "test_issue1592" "--test_no" "1"
	)
	add_test(
		NAME test_issue1592-2-no-double-free-after-write-error-cleansession
		COMMAND "test_issue1592" "--test_no" "2"
	)
endif()


if(PAHO_BUILD_STATIC)
	add_executable(test_issue1592ws-static test_issue1592ws.c)
	target_link_libraries(test_issue1592ws-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1592ws-1-publish-not-masked-after-interrupted-write-static
		COMMAND "test_issue1592ws-static" "--test_no" "1"
	)
	add_test(
		NAME test_issue1592ws-2-publish-not-masked-after-abandoned-write-static
		COMMAND "test_issue1592ws-static" "--test_no" "2"
	)
	add_test(
		NAME test_issue1592ws-3-publish-not-persisted-masked-static
		COMMAND "test_issue1592ws-static" "--test_no" "3"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1592ws test_issue1592ws.c)
	target_link_libraries(test_issue1592ws paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1592ws-1-publish-not-masked-after-interrupted-write
		COMMAND "test_issue1592ws" "--test_no" "1"
	)
	add_test(
		NAME test_issue1592ws-2-publish-not-masked-after-abandoned-write
		COMMAND "test_issue1592ws" "--test_no" "2"
	)
	add_test(
		NAME test_issue1592ws-3-publish-not-persisted-masked
		COMMAND "test_issue1592ws" "--test_no" "3"
	)
endif()
if(PAHO_BUILD_STATIC)
	add_executable(test_pending_write-static test_pending_write.c)
	target_link_libraries(test_pending_write-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_pending_write-1-qos0-write-continued-promptly-static
		COMMAND "test_pending_write-static" "--test_no" "1"
	)
	add_test(
		NAME test_pending_write-2-qos1-write-continued-promptly-static
		COMMAND "test_pending_write-static" "--test_no" "2"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_pending_write test_pending_write.c)
	target_link_libraries(test_pending_write paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_pending_write-1-qos0-write-continued-promptly
		COMMAND "test_pending_write" "--test_no" "1"
	)
	add_test(
		NAME test_pending_write-2-qos1-write-continued-promptly
		COMMAND "test_pending_write" "--test_no" "2"
	)
endif()

if(PAHO_WITH_SSL OR PAHO_WITH_LIBRESSL)
	if(PAHO_BUILD_STATIC)
		add_executable(test_issue1539-static test_issue1539.c)
		target_link_libraries(test_issue1539-static paho-mqtt3as-static ${LIBS_SYSTEM})

		add_test(
			NAME test_issue1539-1-concurrent-connects-no-double-free-static
			COMMAND "test_issue1539-static" "--test_no" "1"
		)
	endif()

	if(PAHO_BUILD_SHARED)
		add_executable(test_issue1539 test_issue1539.c)
		target_link_libraries(test_issue1539 paho-mqtt3as ${LIBS_SYSTEM})

		add_test(
			NAME test_issue1539-1-concurrent-connects-no-double-free
			COMMAND "test_issue1539" "--test_no" "1"
		)
	endif()
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test_issue1541-static test_issue1541.c)
	target_link_libraries(test_issue1541-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1541-1-disconnect-fails-after-connection-lost-static
		COMMAND "test_issue1541-static" "--test_no" "1"
	)
	add_test(
		NAME test_issue1541-2-disconnect-not-ended-by-connect-timeout-static
		COMMAND "test_issue1541-static" "--test_no" "2"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1541 test_issue1541.c)
	target_link_libraries(test_issue1541 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1541-1-disconnect-fails-after-connection-lost
		COMMAND "test_issue1541" "--test_no" "1"
	)
	add_test(
		NAME test_issue1541-2-disconnect-not-ended-by-connect-timeout
		COMMAND "test_issue1541" "--test_no" "2"
	)
endif()

# Issue 1661: a reconnect works through the serverURIs list from the first entry
if(PAHO_BUILD_STATIC)
	add_executable(test_issue1661-static test_issue1661.c)
	target_link_libraries(test_issue1661-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1661-1-reconnect-after-failover-to-last-static
		COMMAND "test_issue1661-static" "--test_no" "1"
	)

	add_test(
		NAME test_issue1661-2-auto-reconnect-after-failover-to-last-static
		COMMAND "test_issue1661-static" "--test_no" "2"
	)

	add_test(
		NAME test_issue1661-3-reconnect-after-connect-to-last-static
		COMMAND "test_issue1661-static" "--test_no" "3"
	)

	add_test(
		NAME test_issue1661-4-auto-reconnect-after-connect-to-last-static
		COMMAND "test_issue1661-static" "--test_no" "4"
	)

	add_test(
		NAME test_issue1661-5-reconnect-after-failed-connect-static
		COMMAND "test_issue1661-static" "--test_no" "5"
	)

	add_test(
		NAME test_issue1661-6-auto-reconnect-after-failed-connect-static
		COMMAND "test_issue1661-static" "--test_no" "6"
	)

	add_test(
		NAME test_issue1661-7-reconnect-after-failed-connect-unresolvable-last-static
		COMMAND "test_issue1661-static" "--test_no" "7"
	)

	add_test(
		NAME test_issue1661-8-auto-reconnect-after-failed-connect-unresolvable-last-static
		COMMAND "test_issue1661-static" "--test_no" "8"
	)

	add_test(
		NAME test_issue1661-9-auto-reconnect-backoff-static
		COMMAND "test_issue1661-static" "--test_no" "9"
	)

	add_test(
		NAME test_issue1661-10-disconnect-from-connectionlost-static
		COMMAND "test_issue1661-static" "--test_no" "10"
	)

	add_test(
		NAME test_issue1661-11-disconnect-from-disconnected-static
		COMMAND "test_issue1661-static" "--test_no" "11"
	)

	add_test(
		NAME test_issue1661-12-disconnect-cancels-queued-connect-static
		COMMAND "test_issue1661-static" "--test_no" "12"
	)

	add_test(
		NAME test_issue1661-13-disconnect-from-subscribe-failure-static
		COMMAND "test_issue1661-static" "--test_no" "13"
	)

	add_test(
		NAME test_issue1661-14-disconnect-then-connect-static
		COMMAND "test_issue1661-static" "--test_no" "14"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1661 test_issue1661.c)
	target_link_libraries(test_issue1661 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1661-1-reconnect-after-failover-to-last
		COMMAND "test_issue1661" "--test_no" "1"
	)

	add_test(
		NAME test_issue1661-2-auto-reconnect-after-failover-to-last
		COMMAND "test_issue1661" "--test_no" "2"
	)

	add_test(
		NAME test_issue1661-3-reconnect-after-connect-to-last
		COMMAND "test_issue1661" "--test_no" "3"
	)

	add_test(
		NAME test_issue1661-4-auto-reconnect-after-connect-to-last
		COMMAND "test_issue1661" "--test_no" "4"
	)

	add_test(
		NAME test_issue1661-5-reconnect-after-failed-connect
		COMMAND "test_issue1661" "--test_no" "5"
	)

	add_test(
		NAME test_issue1661-6-auto-reconnect-after-failed-connect
		COMMAND "test_issue1661" "--test_no" "6"
	)

	add_test(
		NAME test_issue1661-7-reconnect-after-failed-connect-unresolvable-last
		COMMAND "test_issue1661" "--test_no" "7"
	)

	add_test(
		NAME test_issue1661-8-auto-reconnect-after-failed-connect-unresolvable-last
		COMMAND "test_issue1661" "--test_no" "8"
	)

	add_test(
		NAME test_issue1661-9-auto-reconnect-backoff
		COMMAND "test_issue1661" "--test_no" "9"
	)

	add_test(
		NAME test_issue1661-10-disconnect-from-connectionlost
		COMMAND "test_issue1661" "--test_no" "10"
	)

	add_test(
		NAME test_issue1661-11-disconnect-from-disconnected
		COMMAND "test_issue1661" "--test_no" "11"
	)

	add_test(
		NAME test_issue1661-12-disconnect-cancels-queued-connect
		COMMAND "test_issue1661" "--test_no" "12"
	)

	add_test(
		NAME test_issue1661-13-disconnect-from-subscribe-failure
		COMMAND "test_issue1661" "--test_no" "13"
	)

	add_test(
		NAME test_issue1661-14-disconnect-then-connect
		COMMAND "test_issue1661" "--test_no" "14"
	)
endif()

# Issue 1726 (PR): a TLS connect when SSL_CTX_new() fails must fail, not crash.
# The test exits with 77, which CTest reports as skipped, where it cannot make SSL_CTX_new() fail.
if(PAHO_WITH_SSL OR PAHO_WITH_LIBRESSL)
	if(PAHO_BUILD_STATIC)
		add_executable(test_issue1726-static test_issue1726.c)
		target_link_libraries(test_issue1726-static paho-mqtt3as-static ${LIBS_SYSTEM})

		add_executable(test_issue1726-sync-static test_issue1726.c)
		target_compile_definitions(test_issue1726-sync-static PRIVATE ISSUE1726_SYNC)
		target_link_libraries(test_issue1726-sync-static paho-mqtt3cs-static ${LIBS_SYSTEM})

		add_test(
			NAME test_issue1726-1-async-ssl-ctx-new-failure-static
			COMMAND "test_issue1726-static" "--test_no" "1"
		)

		add_test(
			NAME test_issue1726-1-sync-ssl-ctx-new-failure-static
			COMMAND "test_issue1726-sync-static" "--test_no" "1"
		)

		set_tests_properties(
			test_issue1726-1-async-ssl-ctx-new-failure-static
			test_issue1726-1-sync-ssl-ctx-new-failure-static
			PROPERTIES SKIP_RETURN_CODE 77
		)
	endif()

	if(PAHO_BUILD_SHARED)
		add_executable(test_issue1726 test_issue1726.c)
		target_link_libraries(test_issue1726 paho-mqtt3as ${LIBS_SYSTEM})

		add_executable(test_issue1726-sync test_issue1726.c)
		target_compile_definitions(test_issue1726-sync PRIVATE ISSUE1726_SYNC)
		target_link_libraries(test_issue1726-sync paho-mqtt3cs ${LIBS_SYSTEM})

		add_test(
			NAME test_issue1726-1-async-ssl-ctx-new-failure
			COMMAND "test_issue1726" "--test_no" "1"
		)

		add_test(
			NAME test_issue1726-1-sync-ssl-ctx-new-failure
			COMMAND "test_issue1726-sync" "--test_no" "1"
		)

		set_tests_properties(
			test_issue1726-1-async-ssl-ctx-new-failure
			test_issue1726-1-sync-ssl-ctx-new-failure
			PROPERTIES SKIP_RETURN_CODE 77
		)
	endif()
endif()

# Issue 1617: an acknowledgement which does not fit the message it is for
if(PAHO_BUILD_STATIC)
	add_executable(test_issue1617-static test_issue1617.c)
	target_link_libraries(test_issue1617-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1617-1-puback-for-qos2-static
		COMMAND "test_issue1617-static" "--test_no" "1"
	)

	add_test(
		NAME test_issue1617-2-pubcomp-for-qos1-static
		COMMAND "test_issue1617-static" "--test_no" "2"
	)

	add_test(
		NAME test_issue1617-3-pubcomp-before-pubrec-static
		COMMAND "test_issue1617-static" "--test_no" "3"
	)

	add_test(
		NAME test_issue1617-4-pubrec-for-qos1-static
		COMMAND "test_issue1617-static" "--test_no" "4"
	)

	add_test(
		NAME test_issue1617-5-mqtt5-puback-for-qos2-static
		COMMAND "test_issue1617-static" "--test_no" "5"
	)

	add_test(
		NAME test_issue1617-6-mqtt5-pubrec-failure-for-qos1-static
		COMMAND "test_issue1617-static" "--test_no" "6"
	)

	add_test(
		NAME test_issue1617-7-puback-for-qos1-static
		COMMAND "test_issue1617-static" "--test_no" "7"
	)
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test_issue1617sync-static test_issue1617.c)
	target_link_libraries(test_issue1617sync-static paho-mqtt3c-static ${LIBS_SYSTEM})
	target_compile_definitions(test_issue1617sync-static PRIVATE TEST_SYNC)

	add_test(
		NAME test_issue1617-sync-1-puback-for-qos2-static
		COMMAND "test_issue1617sync-static" "--test_no" "1"
	)

	add_test(
		NAME test_issue1617-sync-2-pubcomp-for-qos1-static
		COMMAND "test_issue1617sync-static" "--test_no" "2"
	)

	add_test(
		NAME test_issue1617-sync-3-pubcomp-before-pubrec-static
		COMMAND "test_issue1617sync-static" "--test_no" "3"
	)

	add_test(
		NAME test_issue1617-sync-4-pubrec-for-qos1-static
		COMMAND "test_issue1617sync-static" "--test_no" "4"
	)

	add_test(
		NAME test_issue1617-sync-5-mqtt5-puback-for-qos2-static
		COMMAND "test_issue1617sync-static" "--test_no" "5"
	)

	add_test(
		NAME test_issue1617-sync-6-mqtt5-pubrec-failure-for-qos1-static
		COMMAND "test_issue1617sync-static" "--test_no" "6"
	)

	add_test(
		NAME test_issue1617-sync-7-puback-for-qos1-static
		COMMAND "test_issue1617sync-static" "--test_no" "7"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1617 test_issue1617.c)
	target_link_libraries(test_issue1617 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1617-1-puback-for-qos2
		COMMAND "test_issue1617" "--test_no" "1"
	)

	add_test(
		NAME test_issue1617-2-pubcomp-for-qos1
		COMMAND "test_issue1617" "--test_no" "2"
	)

	add_test(
		NAME test_issue1617-3-pubcomp-before-pubrec
		COMMAND "test_issue1617" "--test_no" "3"
	)

	add_test(
		NAME test_issue1617-4-pubrec-for-qos1
		COMMAND "test_issue1617" "--test_no" "4"
	)

	add_test(
		NAME test_issue1617-5-mqtt5-puback-for-qos2
		COMMAND "test_issue1617" "--test_no" "5"
	)

	add_test(
		NAME test_issue1617-6-mqtt5-pubrec-failure-for-qos1
		COMMAND "test_issue1617" "--test_no" "6"
	)

	add_test(
		NAME test_issue1617-7-puback-for-qos1
		COMMAND "test_issue1617" "--test_no" "7"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1617sync test_issue1617.c)
	target_link_libraries(test_issue1617sync paho-mqtt3c ${LIBS_SYSTEM})
	target_compile_definitions(test_issue1617sync PRIVATE TEST_SYNC)

	add_test(
		NAME test_issue1617-sync-1-puback-for-qos2
		COMMAND "test_issue1617sync" "--test_no" "1"
	)

	add_test(
		NAME test_issue1617-sync-2-pubcomp-for-qos1
		COMMAND "test_issue1617sync" "--test_no" "2"
	)

	add_test(
		NAME test_issue1617-sync-3-pubcomp-before-pubrec
		COMMAND "test_issue1617sync" "--test_no" "3"
	)

	add_test(
		NAME test_issue1617-sync-4-pubrec-for-qos1
		COMMAND "test_issue1617sync" "--test_no" "4"
	)

	add_test(
		NAME test_issue1617-sync-5-mqtt5-puback-for-qos2
		COMMAND "test_issue1617sync" "--test_no" "5"
	)

	add_test(
		NAME test_issue1617-sync-6-mqtt5-pubrec-failure-for-qos1
		COMMAND "test_issue1617sync" "--test_no" "6"
	)

	add_test(
		NAME test_issue1617-sync-7-puback-for-qos1
		COMMAND "test_issue1617sync" "--test_no" "7"
	)
endif()

# An MQTT 5 subscribeMany freed while still queued must free its subscribe options too
if(PAHO_BUILD_STATIC)
	add_executable(test_subscribe_optlist-static test_subscribe_optlist.c)
	target_link_libraries(test_subscribe_optlist-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_subscribe_optlist-1-destroy-with-queued-subscribe-many-static
		COMMAND "test_subscribe_optlist-static"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_subscribe_optlist test_subscribe_optlist.c)
	target_link_libraries(test_subscribe_optlist paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_subscribe_optlist-1-destroy-with-queued-subscribe-many
		COMMAND "test_subscribe_optlist"
	)
endif()


# A duplicate inbound QoS 2 PUBLISH, sent again before the PUBREL. The test uses
# POSIX sockets and threads. It is built for MQTTAsync with TEST_ASYNC, as a program
# of its own, as the MQTTClient and MQTTAsync libraries can't be linked into one.
if(NOT WIN32)
	foreach(SUFFIX -static "")
		if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
			add_executable(test_sync_duplicate_qos2${SUFFIX} test_duplicate_qos2.c)
			target_link_libraries(test_sync_duplicate_qos2${SUFFIX} paho-mqtt3c${SUFFIX} ${LIBS_SYSTEM})

			add_executable(test_async_duplicate_qos2${SUFFIX} test_duplicate_qos2.c)
			target_link_libraries(test_async_duplicate_qos2${SUFFIX} paho-mqtt3a${SUFFIX} ${LIBS_SYSTEM})
			target_compile_definitions(test_async_duplicate_qos2${SUFFIX} PRIVATE TEST_ASYNC)

			foreach(API sync async)
				add_test(
					NAME test_${API}_duplicate_qos2-1-mqtt5${SUFFIX}
					COMMAND "test_${API}_duplicate_qos2${SUFFIX}" "--test_no" "1"
				)
				add_test(
					NAME test_${API}_duplicate_qos2-2-mqtt311${SUFFIX}
					COMMAND "test_${API}_duplicate_qos2${SUFFIX}" "--test_no" "2"
				)
			endforeach()
		endif()
	endforeach()
endif()


if(PAHO_BUILD_STATIC)
	add_executable(test_issue1727-static test_issue1727.c)
	target_link_libraries(test_issue1727-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1727-1-create-options-initializer-version-static
		COMMAND "test_issue1727-static" "--test_no" "1"
	)

	add_test(
		NAME test_issue1727-2-persistqos0-off-version3-static
		COMMAND "test_issue1727-static" "--test_no" "2"
	)

	add_test(
		NAME test_issue1727-3-persistqos0-on-version3-static
		COMMAND "test_issue1727-static" "--test_no" "3"
	)

	add_test(
		NAME test_issue1727-4-persistqos0-ignored-version2-static
		COMMAND "test_issue1727-static" "--test_no" "4"
	)

	add_test(
		NAME test_issue1727-5-no-read-past-older-versions-static
		COMMAND "test_issue1727-static" "--test_no" "5"
	)

	add_test(
		NAME test_issue1727-6-no-read-past-older-connect-options-static
		COMMAND "test_issue1727-static" "--test_no" "6"
	)

	add_test(
		NAME test_issue1727-7-no-read-past-older-response-options-static
		COMMAND "test_issue1727-static" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER}
	)

	add_test(
		NAME test_issue1727-8-mqtt5-sendmessage-no-write-to-response-options-static
		COMMAND "test_issue1727-static" "--test_no" "8" "--connection" ${MQTT_TEST_BROKER}
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1727 test_issue1727.c)
	target_link_libraries(test_issue1727 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1727-1-create-options-initializer-version
		COMMAND "test_issue1727" "--test_no" "1"
	)

	add_test(
		NAME test_issue1727-2-persistqos0-off-version3
		COMMAND "test_issue1727" "--test_no" "2"
	)

	add_test(
		NAME test_issue1727-3-persistqos0-on-version3
		COMMAND "test_issue1727" "--test_no" "3"
	)

	add_test(
		NAME test_issue1727-4-persistqos0-ignored-version2
		COMMAND "test_issue1727" "--test_no" "4"
	)

	add_test(
		NAME test_issue1727-5-no-read-past-older-versions
		COMMAND "test_issue1727" "--test_no" "5"
	)

	add_test(
		NAME test_issue1727-6-no-read-past-older-connect-options
		COMMAND "test_issue1727" "--test_no" "6"
	)

	add_test(
		NAME test_issue1727-7-no-read-past-older-response-options
		COMMAND "test_issue1727" "--test_no" "7" "--connection" ${MQTT_TEST_BROKER}
	)

	add_test(
		NAME test_issue1727-8-mqtt5-sendmessage-no-write-to-response-options
		COMMAND "test_issue1727" "--test_no" "8" "--connection" ${MQTT_TEST_BROKER}
	)
endif()


if(PAHO_BUILD_STATIC)
	add_executable(test_issue1619-static test_issue1619.c)
	target_link_libraries(test_issue1619-static paho-mqtt3c-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1619-1-sync-server-disconnect-with-disconnected-static
		COMMAND "test_issue1619-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)

	add_test(
		NAME test_issue1619-2-sync-server-disconnect-static
		COMMAND "test_issue1619-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1619 test_issue1619.c)
	target_link_libraries(test_issue1619 paho-mqtt3c ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1619-1-sync-server-disconnect-with-disconnected
		COMMAND "test_issue1619" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)

	add_test(
		NAME test_issue1619-2-sync-server-disconnect
		COMMAND "test_issue1619" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
endif()

# Security report 1328: the sync client, without callbacks, leaked a server DISCONNECT
if(PAHO_BUILD_STATIC)
	add_executable(test_sync_server_disconnect-static test_sync_server_disconnect.c)
	target_link_libraries(test_sync_server_disconnect-static paho-mqtt3c-static ${LIBS_SYSTEM})

	add_test(
		NAME test_sync_server_disconnect-1-receive-static
		COMMAND "test_sync_server_disconnect-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)

	add_test(
		NAME test_sync_server_disconnect-2-yield-static
		COMMAND "test_sync_server_disconnect-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)

	add_test(
		NAME test_sync_server_disconnect-3-other-client-connecting-static
		COMMAND "test_sync_server_disconnect-static" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_sync_server_disconnect test_sync_server_disconnect.c)
	target_link_libraries(test_sync_server_disconnect paho-mqtt3c ${LIBS_SYSTEM})

	add_test(
		NAME test_sync_server_disconnect-1-receive
		COMMAND "test_sync_server_disconnect" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)

	add_test(
		NAME test_sync_server_disconnect-2-yield
		COMMAND "test_sync_server_disconnect" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)

	add_test(
		NAME test_sync_server_disconnect-3-other-client-connecting
		COMMAND "test_sync_server_disconnect" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
endif()

# Security report 1570: the sync client freed a message while messageArrived was using it
if(PAHO_BUILD_STATIC)
	add_executable(test_sync_message_in_callback-static test_sync_message_in_callback.c)
	target_link_libraries(test_sync_message_in_callback-static paho-mqtt3c-static ${LIBS_SYSTEM})

	add_test(
		NAME test_sync_message_in_callback-1-callback-frees-static
		COMMAND "test_sync_message_in_callback-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)

	add_test(
		NAME test_sync_message_in_callback-2-callback-keeps-static
		COMMAND "test_sync_message_in_callback-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_sync_message_in_callback test_sync_message_in_callback.c)
	target_link_libraries(test_sync_message_in_callback paho-mqtt3c ${LIBS_SYSTEM})

	add_test(
		NAME test_sync_message_in_callback-1-callback-frees
		COMMAND "test_sync_message_in_callback" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)

	add_test(
		NAME test_sync_message_in_callback-2-callback-keeps
		COMMAND "test_sync_message_in_callback" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
endif()

# Security report 1568: the async client matched an ack to a command of the wrong type
if(PAHO_BUILD_STATIC)
	add_executable(test_async_wrong_ack-static test_async_wrong_ack.c)
	target_link_libraries(test_async_wrong_ack-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_async_wrong_ack-1-publish-suback-static
		COMMAND "test_async_wrong_ack-static" "--test_no" "1"
	)

	add_test(
		NAME test_async_wrong_ack-2-subscribe-puback-static
		COMMAND "test_async_wrong_ack-static" "--test_no" "2"
	)

	add_test(
		NAME test_async_wrong_ack-3-unsubscribe-suback-static
		COMMAND "test_async_wrong_ack-static" "--test_no" "3"
	)

	add_test(
		NAME test_async_wrong_ack-4-subscribe-unsuback-static
		COMMAND "test_async_wrong_ack-static" "--test_no" "4"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_async_wrong_ack test_async_wrong_ack.c)
	target_link_libraries(test_async_wrong_ack paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_async_wrong_ack-1-publish-suback
		COMMAND "test_async_wrong_ack" "--test_no" "1"
	)

	add_test(
		NAME test_async_wrong_ack-2-subscribe-puback
		COMMAND "test_async_wrong_ack" "--test_no" "2"
	)

	add_test(
		NAME test_async_wrong_ack-3-unsubscribe-suback
		COMMAND "test_async_wrong_ack" "--test_no" "3"
	)

	add_test(
		NAME test_async_wrong_ack-4-subscribe-unsuback
		COMMAND "test_async_wrong_ack" "--test_no" "4"
	)
endif()

# Security report 1307: the async client searched its list of clients for a continued write without its mutex
if(PAHO_BUILD_STATIC)
	add_executable(test_async_write_continue-static test_async_write_continue.c)
	target_link_libraries(test_async_write_continue-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_async_write_continue-1-create-destroy-during-partial-writes-static
		COMMAND "test_async_write_continue-static" "--test_no" "1"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_async_write_continue test_async_write_continue.c)
	target_link_libraries(test_async_write_continue paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_async_write_continue-1-create-destroy-during-partial-writes
		COMMAND "test_async_write_continue" "--test_no" "1"
	)
endif()

# Issue 1744: a SUBACK with the wrong number of return codes
if(PAHO_BUILD_STATIC)
	add_executable(test_issue1744-static test_issue1744.c)
	target_link_libraries(test_issue1744-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1744-1-3-topics-1-code-static
		COMMAND "test_issue1744-static" "--test_no" "1"
	)

	add_test(
		NAME test_issue1744-2-3-topics-2-codes-static
		COMMAND "test_issue1744-static" "--test_no" "2"
	)

	add_test(
		NAME test_issue1744-3-2-topics-3-codes-static
		COMMAND "test_issue1744-static" "--test_no" "3"
	)

	add_test(
		NAME test_issue1744-4-mqtt5-3-topics-1-code-static
		COMMAND "test_issue1744-static" "--test_no" "4"
	)

	add_test(
		NAME test_issue1744-5-mqtt5-1-topic-2-codes-static
		COMMAND "test_issue1744-static" "--test_no" "5"
	)

	add_test(
		NAME test_issue1744-6-1-topic-1-code-static
		COMMAND "test_issue1744-static" "--test_no" "6"
	)

	add_test(
		NAME test_issue1744-7-3-topics-3-codes-static
		COMMAND "test_issue1744-static" "--test_no" "7"
	)

	add_test(
		NAME test_issue1744-8-mqtt5-1-topic-1-code-static
		COMMAND "test_issue1744-static" "--test_no" "8"
	)

	add_test(
		NAME test_issue1744-9-mqtt5-3-topics-3-codes-static
		COMMAND "test_issue1744-static" "--test_no" "9"
	)
endif()

if(PAHO_BUILD_STATIC)
	add_executable(test_issue1744sync-static test_issue1744.c)
	target_link_libraries(test_issue1744sync-static paho-mqtt3c-static ${LIBS_SYSTEM})
	target_compile_definitions(test_issue1744sync-static PRIVATE TEST_SYNC)

	add_test(
		NAME test_issue1744-sync-1-3-topics-1-code-static
		COMMAND "test_issue1744sync-static" "--test_no" "1"
	)

	add_test(
		NAME test_issue1744-sync-2-3-topics-2-codes-static
		COMMAND "test_issue1744sync-static" "--test_no" "2"
	)

	add_test(
		NAME test_issue1744-sync-3-2-topics-3-codes-static
		COMMAND "test_issue1744sync-static" "--test_no" "3"
	)

	add_test(
		NAME test_issue1744-sync-4-mqtt5-3-topics-1-code-static
		COMMAND "test_issue1744sync-static" "--test_no" "4"
	)

	add_test(
		NAME test_issue1744-sync-5-mqtt5-1-topic-2-codes-static
		COMMAND "test_issue1744sync-static" "--test_no" "5"
	)

	add_test(
		NAME test_issue1744-sync-6-1-topic-1-code-static
		COMMAND "test_issue1744sync-static" "--test_no" "6"
	)

	add_test(
		NAME test_issue1744-sync-7-3-topics-3-codes-static
		COMMAND "test_issue1744sync-static" "--test_no" "7"
	)

	add_test(
		NAME test_issue1744-sync-8-mqtt5-1-topic-1-code-static
		COMMAND "test_issue1744sync-static" "--test_no" "8"
	)

	add_test(
		NAME test_issue1744-sync-9-mqtt5-3-topics-3-codes-static
		COMMAND "test_issue1744sync-static" "--test_no" "9"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1744 test_issue1744.c)
	target_link_libraries(test_issue1744 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1744-1-3-topics-1-code
		COMMAND "test_issue1744" "--test_no" "1"
	)

	add_test(
		NAME test_issue1744-2-3-topics-2-codes
		COMMAND "test_issue1744" "--test_no" "2"
	)

	add_test(
		NAME test_issue1744-3-2-topics-3-codes
		COMMAND "test_issue1744" "--test_no" "3"
	)

	add_test(
		NAME test_issue1744-4-mqtt5-3-topics-1-code
		COMMAND "test_issue1744" "--test_no" "4"
	)

	add_test(
		NAME test_issue1744-5-mqtt5-1-topic-2-codes
		COMMAND "test_issue1744" "--test_no" "5"
	)

	add_test(
		NAME test_issue1744-6-1-topic-1-code
		COMMAND "test_issue1744" "--test_no" "6"
	)

	add_test(
		NAME test_issue1744-7-3-topics-3-codes
		COMMAND "test_issue1744" "--test_no" "7"
	)

	add_test(
		NAME test_issue1744-8-mqtt5-1-topic-1-code
		COMMAND "test_issue1744" "--test_no" "8"
	)

	add_test(
		NAME test_issue1744-9-mqtt5-3-topics-3-codes
		COMMAND "test_issue1744" "--test_no" "9"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1744sync test_issue1744.c)
	target_link_libraries(test_issue1744sync paho-mqtt3c ${LIBS_SYSTEM})
	target_compile_definitions(test_issue1744sync PRIVATE TEST_SYNC)

	add_test(
		NAME test_issue1744-sync-1-3-topics-1-code
		COMMAND "test_issue1744sync" "--test_no" "1"
	)

	add_test(
		NAME test_issue1744-sync-2-3-topics-2-codes
		COMMAND "test_issue1744sync" "--test_no" "2"
	)

	add_test(
		NAME test_issue1744-sync-3-2-topics-3-codes
		COMMAND "test_issue1744sync" "--test_no" "3"
	)

	add_test(
		NAME test_issue1744-sync-4-mqtt5-3-topics-1-code
		COMMAND "test_issue1744sync" "--test_no" "4"
	)

	add_test(
		NAME test_issue1744-sync-5-mqtt5-1-topic-2-codes
		COMMAND "test_issue1744sync" "--test_no" "5"
	)

	add_test(
		NAME test_issue1744-sync-6-1-topic-1-code
		COMMAND "test_issue1744sync" "--test_no" "6"
	)

	add_test(
		NAME test_issue1744-sync-7-3-topics-3-codes
		COMMAND "test_issue1744sync" "--test_no" "7"
	)

	add_test(
		NAME test_issue1744-sync-8-mqtt5-1-topic-1-code
		COMMAND "test_issue1744sync" "--test_no" "8"
	)

	add_test(
		NAME test_issue1744-sync-9-mqtt5-3-topics-3-codes
		COMMAND "test_issue1744sync" "--test_no" "9"
	)
endif()

# Issue 1741: a persistence key with no '-'
if(PAHO_BUILD_STATIC)
	add_executable(test_issue1741-static test_issue1741.c)
	target_link_libraries(test_issue1741-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1741-1-key-without-hyphen-static
		COMMAND "test_issue1741-static"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1741 test_issue1741.c)
	target_link_libraries(test_issue1741 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1741-1-key-without-hyphen
		COMMAND "test_issue1741"
	)
endif()

# Issue 1749: MQTTAsync_disconnect() didn't send DISCONNECT
if(PAHO_BUILD_STATIC)
	add_executable(test_issue1749-static test_issue1749.c)
	target_link_libraries(test_issue1749-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1749-1-mqtt311-disconnect-static
		COMMAND "test_issue1749-static" "--test_no" "1"
	)

	add_test(
		NAME test_issue1749-2-mqtt5-disconnect-static
		COMMAND "test_issue1749-static" "--test_no" "2"
	)

	add_test(
		NAME test_issue1749-3-mqtt5-disconnect-reason-code-static
		COMMAND "test_issue1749-static" "--test_no" "3"
	)

	add_test(
		NAME test_issue1749-4-mqtt311-destroy-static
		COMMAND "test_issue1749-static" "--test_no" "4"
	)

	add_test(
		NAME test_issue1749-5-mqtt5-destroy-static
		COMMAND "test_issue1749-static" "--test_no" "5"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1749 test_issue1749.c)
	target_link_libraries(test_issue1749 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1749-1-mqtt311-disconnect
		COMMAND "test_issue1749" "--test_no" "1"
	)

	add_test(
		NAME test_issue1749-2-mqtt5-disconnect
		COMMAND "test_issue1749" "--test_no" "2"
	)

	add_test(
		NAME test_issue1749-3-mqtt5-disconnect-reason-code
		COMMAND "test_issue1749" "--test_no" "3"
	)

	add_test(
		NAME test_issue1749-4-mqtt311-destroy
		COMMAND "test_issue1749" "--test_no" "4"
	)

	add_test(
		NAME test_issue1749-5-mqtt5-destroy
		COMMAND "test_issue1749" "--test_no" "5"
	)
endif()

# The user and password of an HTTP proxy URL. The test uses POSIX sockets and threads.
if(NOT WIN32)
	set(PROXY_AUTH_NAMES "" escape percent-at-end percent-not-hex percent-one-hex)

	foreach(SUFFIX -static "")
		if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
			add_executable(test_proxy_auth${SUFFIX} test_proxy_auth.c)
			target_link_libraries(test_proxy_auth${SUFFIX} paho-mqtt3c${SUFFIX} ${LIBS_SYSTEM})

			foreach(TEST_NO 1 2 3 4)
				list(GET PROXY_AUTH_NAMES ${TEST_NO} TEST_NAME)
				add_test(
					NAME test_proxy_auth-${TEST_NO}-${TEST_NAME}${SUFFIX}
					COMMAND "test_proxy_auth${SUFFIX}" "--test_no" "${TEST_NO}"
				)
				# without the fix, the connect never returns
				set_tests_properties(test_proxy_auth-${TEST_NO}-${TEST_NAME}${SUFFIX} PROPERTIES TIMEOUT 30)
			endforeach()
		endif()
	endforeach()
endif()

# A connect is ignored while another connect is in progress
if(PAHO_BUILD_STATIC)
	add_executable(test_connect_in_progress-static test_connect_in_progress.c)
	target_link_libraries(test_connect_in_progress-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_connect_in_progress-1-mqtt311-ignored-while-waiting-static
		COMMAND "test_connect_in_progress-static" "--test_no" "1"
	)

	add_test(
		NAME test_connect_in_progress-2-mqtt5-ignored-while-waiting-static
		COMMAND "test_connect_in_progress-static" "--test_no" "2"
	)

	add_test(
		NAME test_connect_in_progress-3-mqtt311-ignored-at-once-static
		COMMAND "test_connect_in_progress-static" "--test_no" "3"
	)

	add_test(
		NAME test_connect_in_progress-4-mqtt311-accepted-from-onfailure-static
		COMMAND "test_connect_in_progress-static" "--test_no" "4"
	)

	add_test(
		NAME test_connect_in_progress-5-mqtt5-accepted-from-onfailure-static
		COMMAND "test_connect_in_progress-static" "--test_no" "5"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_connect_in_progress test_connect_in_progress.c)
	target_link_libraries(test_connect_in_progress paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_connect_in_progress-1-mqtt311-ignored-while-waiting
		COMMAND "test_connect_in_progress" "--test_no" "1"
	)

	add_test(
		NAME test_connect_in_progress-2-mqtt5-ignored-while-waiting
		COMMAND "test_connect_in_progress" "--test_no" "2"
	)

	add_test(
		NAME test_connect_in_progress-3-mqtt311-ignored-at-once
		COMMAND "test_connect_in_progress" "--test_no" "3"
	)

	add_test(
		NAME test_connect_in_progress-4-mqtt311-accepted-from-onfailure
		COMMAND "test_connect_in_progress" "--test_no" "4"
	)

	add_test(
		NAME test_connect_in_progress-5-mqtt5-accepted-from-onfailure
		COMMAND "test_connect_in_progress" "--test_no" "5"
	)
endif()


foreach(SUFFIX -static "")
	if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
		add_executable(test_queue_persistence${SUFFIX} test_queue_persistence.c mem_persistence.c)
		target_link_libraries(test_queue_persistence${SUFFIX} paho-mqtt3c${SUFFIX} ${LIBS_SYSTEM})

		add_executable(test_queue_persistence_async${SUFFIX} test_queue_persistence.c mem_persistence.c)
		target_link_libraries(test_queue_persistence_async${SUFFIX} paho-mqtt3a${SUFFIX} ${LIBS_SYSTEM})
		target_compile_definitions(test_queue_persistence_async${SUFFIX} PRIVATE TEST_ASYNC)

		foreach(NAME test_queue_persistence test_queue_persistence_async)
			add_test(
				NAME ${NAME}-1-restore-queued-messages${SUFFIX}
				COMMAND "${NAME}${SUFFIX}" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
			)

			add_test(
				NAME ${NAME}-2-restore-queued-messages-mqtt5${SUFFIX}
				COMMAND "${NAME}${SUFFIX}" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
			)

			add_test(
				NAME ${NAME}-3-corrupt-queue-entries${SUFFIX}
				COMMAND "${NAME}${SUFFIX}" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
			)
		endforeach()
	endif()
endforeach()

foreach(SUFFIX -static "")
	if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
		add_executable(test_persistence_restore${SUFFIX} test_persistence_restore.c)
		target_link_libraries(test_persistence_restore${SUFFIX} paho-mqtt3c${SUFFIX} ${LIBS_SYSTEM})

		add_test(
			NAME test_persistence_restore-1-damaged-packets${SUFFIX}
			COMMAND "test_persistence_restore${SUFFIX}" "--test_no" "1"
		)

		add_test(
			NAME test_persistence_restore-2-queue-read-failure${SUFFIX}
			COMMAND "test_persistence_restore${SUFFIX}" "--test_no" "2"
		)
	endif()
endforeach()


if(PAHO_BUILD_STATIC)
	add_executable(test_trace_callback-static test_trace_callback.c)
	target_link_libraries(test_trace_callback-static paho-mqtt3c-static ${LIBS_SYSTEM})

	add_test(
		NAME test_trace_callback-sync-1-callback-called-static
		COMMAND "test_trace_callback-static" "--test_no" "1"
	)

	add_test(
		NAME test_trace_callback-sync-2-trace-level-static
		COMMAND "test_trace_callback-static" "--test_no" "2"
	)

	add_test(
		NAME test_trace_callback-sync-3-null-callback-static
		COMMAND "test_trace_callback-static" "--test_no" "3"
	)

	add_test(
		NAME test_trace_callback-sync-4-replace-callback-static
		COMMAND "test_trace_callback-static" "--test_no" "4"
	)

	add_executable(test_trace_callback_async-static test_trace_callback.c)
	target_link_libraries(test_trace_callback_async-static paho-mqtt3a-static ${LIBS_SYSTEM})
	target_compile_definitions(test_trace_callback_async-static PRIVATE TEST_ASYNC)

	add_test(
		NAME test_trace_callback-async-1-callback-called-static
		COMMAND "test_trace_callback_async-static" "--test_no" "1"
	)

	add_test(
		NAME test_trace_callback-async-2-trace-level-static
		COMMAND "test_trace_callback_async-static" "--test_no" "2"
	)

	add_test(
		NAME test_trace_callback-async-3-null-callback-static
		COMMAND "test_trace_callback_async-static" "--test_no" "3"
	)

	add_test(
		NAME test_trace_callback-async-4-replace-callback-static
		COMMAND "test_trace_callback_async-static" "--test_no" "4"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_trace_callback test_trace_callback.c)
	target_link_libraries(test_trace_callback paho-mqtt3c ${LIBS_SYSTEM})

	add_test(
		NAME test_trace_callback-sync-1-callback-called
		COMMAND "test_trace_callback" "--test_no" "1"
	)

	add_test(
		NAME test_trace_callback-sync-2-trace-level
		COMMAND "test_trace_callback" "--test_no" "2"
	)

	add_test(
		NAME test_trace_callback-sync-3-null-callback
		COMMAND "test_trace_callback" "--test_no" "3"
	)

	add_test(
		NAME test_trace_callback-sync-4-replace-callback
		COMMAND "test_trace_callback" "--test_no" "4"
	)

	add_executable(test_trace_callback_async test_trace_callback.c)
	target_link_libraries(test_trace_callback_async paho-mqtt3a ${LIBS_SYSTEM})
	target_compile_definitions(test_trace_callback_async PRIVATE TEST_ASYNC)

	add_test(
		NAME test_trace_callback-async-1-callback-called
		COMMAND "test_trace_callback_async" "--test_no" "1"
	)

	add_test(
		NAME test_trace_callback-async-2-trace-level
		COMMAND "test_trace_callback_async" "--test_no" "2"
	)

	add_test(
		NAME test_trace_callback-async-3-null-callback
		COMMAND "test_trace_callback_async" "--test_no" "3"
	)

	add_test(
		NAME test_trace_callback-async-4-replace-callback
		COMMAND "test_trace_callback_async" "--test_no" "4"
	)
endif()

# the test uses POSIX sockets and threads, and OpenSSL for the WebSocket handshake
if(NOT WIN32 AND PAHO_WITH_SSL)
	if(PAHO_BUILD_STATIC)
		add_executable(test_websocket_frames-static test_websocket_frames.c)
		target_link_libraries(test_websocket_frames-static paho-mqtt3cs-static ${LIBS_SYSTEM})

		add_test(
			NAME test_websocket_frames-1-16-bit-payload-length-static
			COMMAND "test_websocket_frames-static" "--test_no" "1"
		)

		add_test(
			NAME test_websocket_frames-2-64-bit-payload-length-static
			COMMAND "test_websocket_frames-static" "--test_no" "2"
		)

		add_test(
			NAME test_websocket_frames-3-length-2-64-minus-1-static
			COMMAND "test_websocket_frames-static" "--test_no" "3"
		)

		add_test(
			NAME test_websocket_frames-4-length-over-limit-static
			COMMAND "test_websocket_frames-static" "--test_no" "4"
		)
	endif()
	if(PAHO_BUILD_SHARED)
		add_executable(test_websocket_frames test_websocket_frames.c)
		target_link_libraries(test_websocket_frames paho-mqtt3cs ${LIBS_SYSTEM})

		add_test(
			NAME test_websocket_frames-1-16-bit-payload-length
			COMMAND "test_websocket_frames" "--test_no" "1"
		)

		add_test(
			NAME test_websocket_frames-2-64-bit-payload-length
			COMMAND "test_websocket_frames" "--test_no" "2"
		)

		add_test(
			NAME test_websocket_frames-3-length-2-64-minus-1
			COMMAND "test_websocket_frames" "--test_no" "3"
		)

		add_test(
			NAME test_websocket_frames-4-length-over-limit
			COMMAND "test_websocket_frames" "--test_no" "4"
		)
	endif()
endif()

# WebSocket control frames between the frames of a packet, and the WebSocket data of two
# connections kept apart: as test_websocket_frames, POSIX sockets and threads, and OpenSSL
if(NOT WIN32 AND PAHO_WITH_SSL)
	if(PAHO_BUILD_STATIC)
		add_executable(test_websocket_control_frames-static test_websocket_control_frames.c)
		target_link_libraries(test_websocket_control_frames-static paho-mqtt3cs-static ${LIBS_SYSTEM})

		add_test(
			NAME test_websocket_control_frames-1-ping-static
			COMMAND "test_websocket_control_frames-static" "--test_no" "1"
		)

		add_test(
			NAME test_websocket_control_frames-2-pong-static
			COMMAND "test_websocket_control_frames-static" "--test_no" "2"
		)

		add_test(
			NAME test_websocket_control_frames-3-close-static
			COMMAND "test_websocket_control_frames-static" "--test_no" "3"
		)

		add_test(
			NAME test_websocket_control_frames-4-ping-between-fragments-static
			COMMAND "test_websocket_control_frames-static" "--test_no" "4"
		)

		add_test(
			NAME test_websocket_control_frames-5-two-connections-static
			COMMAND "test_websocket_control_frames-static" "--test_no" "5"
		)
	endif()
	if(PAHO_BUILD_SHARED)
		add_executable(test_websocket_control_frames test_websocket_control_frames.c)
		target_link_libraries(test_websocket_control_frames paho-mqtt3cs ${LIBS_SYSTEM})

		add_test(
			NAME test_websocket_control_frames-1-ping
			COMMAND "test_websocket_control_frames" "--test_no" "1"
		)

		add_test(
			NAME test_websocket_control_frames-2-pong
			COMMAND "test_websocket_control_frames" "--test_no" "2"
		)

		add_test(
			NAME test_websocket_control_frames-3-close
			COMMAND "test_websocket_control_frames" "--test_no" "3"
		)

		add_test(
			NAME test_websocket_control_frames-4-ping-between-fragments
			COMMAND "test_websocket_control_frames" "--test_no" "4"
		)

		add_test(
			NAME test_websocket_control_frames-5-two-connections
			COMMAND "test_websocket_control_frames" "--test_no" "5"
		)
	endif()
endif()

# Issue 1653: the test uses POSIX sockets and threads
if(NOT WIN32)
	if(PAHO_BUILD_STATIC)
		add_executable(test_issue1653-static test_issue1653.c)
		target_link_libraries(test_issue1653-static paho-mqtt3c-static ${LIBS_SYSTEM})

		add_test(
			NAME test_issue1653-1-direct-port-static
			COMMAND "test_issue1653-static" "--test_no" "1"
		)

		add_test(
			NAME test_issue1653-2-proxy-default-port-static
			COMMAND "test_issue1653-static" "--test_no" "2"
		)

		add_test(
			NAME test_issue1653-3-proxy-port-static
			COMMAND "test_issue1653-static" "--test_no" "3"
		)

		add_test(
			NAME test_issue1653-4-proxy-ipv6-static
			COMMAND "test_issue1653-static" "--test_no" "4"
		)
	endif()
	if(PAHO_BUILD_SHARED)
		add_executable(test_issue1653 test_issue1653.c)
		target_link_libraries(test_issue1653 paho-mqtt3c ${LIBS_SYSTEM})

		add_test(
			NAME test_issue1653-1-direct-port
			COMMAND "test_issue1653" "--test_no" "1"
		)

		add_test(
			NAME test_issue1653-2-proxy-default-port
			COMMAND "test_issue1653" "--test_no" "2"
		)

		add_test(
			NAME test_issue1653-3-proxy-port
			COMMAND "test_issue1653" "--test_no" "3"
		)

		add_test(
			NAME test_issue1653-4-proxy-ipv6
			COMMAND "test_issue1653" "--test_no" "4"
		)
	endif()
endif()

# The test calls the packet deserialization functions, which the static library has
if(PAHO_BUILD_STATIC)
	add_executable(test_malformed_packets-static test_malformed_packets.c)
	target_link_libraries(test_malformed_packets-static paho-mqtt3c-static ${LIBS_SYSTEM})

	add_test(
		NAME test_malformed_packets-1-publish-no-packet-id-static
		COMMAND "test_malformed_packets-static" "--test_no" "1"
	)

	add_test(
		NAME test_malformed_packets-2-publish-bad-properties-static
		COMMAND "test_malformed_packets-static" "--test_no" "2"
	)

	add_test(
		NAME test_malformed_packets-3-suback-no-reason-codes-static
		COMMAND "test_malformed_packets-static" "--test_no" "3"
	)

	add_test(
		NAME test_malformed_packets-4-unsuback-no-reason-codes-static
		COMMAND "test_malformed_packets-static" "--test_no" "4"
	)
endif()

# Packets which the client does not expect from a server. The test is built for
# MQTTAsync with TEST_ASYNC, as a program of its own, as the MQTTClient and
# MQTTAsync libraries can't be linked into one.
foreach(SUFFIX -static "")
	if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
		add_executable(test_sync_unexpected_packets${SUFFIX} test_unexpected_packets.c)
		target_link_libraries(test_sync_unexpected_packets${SUFFIX} paho-mqtt3c${SUFFIX} ${LIBS_SYSTEM})

		add_executable(test_async_unexpected_packets${SUFFIX} test_unexpected_packets.c)
		target_link_libraries(test_async_unexpected_packets${SUFFIX} paho-mqtt3a${SUFFIX} ${LIBS_SYSTEM})
		target_compile_definitions(test_async_unexpected_packets${SUFFIX} PRIVATE TEST_ASYNC)

		foreach(API sync async)
			add_test(
				NAME test_${API}_unexpected_packets-1-auth-freed${SUFFIX}
				COMMAND "test_${API}_unexpected_packets${SUFFIX}" "--test_no" "1"
			)
		endforeach()
		add_test(
			NAME test_async_unexpected_packets-2-pingreq-not-freed${SUFFIX}
			COMMAND "test_async_unexpected_packets${SUFFIX}" "--test_no" "2"
		)
		add_test(
			NAME test_sync_unexpected_packets-3-auth-freed-by-receive${SUFFIX}
			COMMAND "test_sync_unexpected_packets${SUFFIX}" "--test_no" "3"
		)
	endif()
endforeach()

# MQTTClient_connect, when the options ask for MQTT 5
if(PAHO_BUILD_STATIC)
	add_executable(test_sync_connect_response-static test_sync_connect_response.c)
	target_link_libraries(test_sync_connect_response-static paho-mqtt3c-static ${LIBS_SYSTEM})

	add_test(
		NAME test_sync_connect_response-1-connect-mqtt5-rejected-static
		COMMAND "test_sync_connect_response-static" "--test_no" "1"
	)
	add_test(
		NAME test_sync_connect_response-2-connect5-static
		COMMAND "test_sync_connect_response-static" "--test_no" "2"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_sync_connect_response test_sync_connect_response.c)
	target_link_libraries(test_sync_connect_response paho-mqtt3c ${LIBS_SYSTEM})

	add_test(
		NAME test_sync_connect_response-1-connect-mqtt5-rejected
		COMMAND "test_sync_connect_response" "--test_no" "1"
	)
	add_test(
		NAME test_sync_connect_response-2-connect5
		COMMAND "test_sync_connect_response" "--test_no" "2"
	)
endif()

# The HTTP proxy settings over several connects of one client. The test uses
# POSIX sockets and threads. The MQTTAsync test is built into a program of its
# own, as the MQTTClient and MQTTAsync libraries can't be linked into one.
if(NOT WIN32)
	foreach(SUFFIX -static "")
		if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
			add_executable(test_proxy_leak${SUFFIX} test_proxy_leak.c)
			target_link_libraries(test_proxy_leak${SUFFIX} paho-mqtt3c${SUFFIX} ${LIBS_SYSTEM})

			add_executable(test_proxy_leak_async${SUFFIX} test_proxy_leak.c)
			target_link_libraries(test_proxy_leak_async${SUFFIX} paho-mqtt3a${SUFFIX} ${LIBS_SYSTEM})
			target_compile_definitions(test_proxy_leak_async${SUFFIX} PRIVATE TEST_ASYNC)

			add_test(
				NAME test_proxy_leak-1-sync-connect-twice${SUFFIX}
				COMMAND "test_proxy_leak${SUFFIX}" "--test_no" "1"
			)
			add_test(
				NAME test_proxy_leak-2-async-connect-twice${SUFFIX}
				COMMAND "test_proxy_leak_async${SUFFIX}" "--test_no" "2"
			)
			add_test(
				NAME test_proxy_leak-3-sync-connect-without-proxy${SUFFIX}
				COMMAND "test_proxy_leak${SUFFIX}" "--test_no" "3"
			)
		endif()
	endforeach()
endif()


if(PAHO_BUILD_STATIC)
	add_executable(test_create_cleanup-static test_create_cleanup.c)
	target_link_libraries(test_create_cleanup-static paho-mqtt3c-static ${LIBS_SYSTEM})

	add_test(
		NAME test_create_cleanup-1-persistence-open-fails-static
		COMMAND "test_create_cleanup-static" "--test_no" "1"
	)

	add_test(
		NAME test_create_cleanup-2-persistence-restore-fails-static
		COMMAND "test_create_cleanup-static" "--test_no" "2"
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_create_cleanup test_create_cleanup.c)
	target_link_libraries(test_create_cleanup paho-mqtt3c ${LIBS_SYSTEM})

	add_test(
		NAME test_create_cleanup-1-persistence-open-fails
		COMMAND "test_create_cleanup" "--test_no" "1"
	)

	add_test(
		NAME test_create_cleanup-2-persistence-restore-fails
		COMMAND "test_create_cleanup" "--test_no" "2"
	)
endif()

# The CONNECT request to an HTTP proxy. The test uses POSIX sockets and threads,
# and with TLS also tests ssl and wss, whose CONNECT request is sent before the
# TLS handshake.
if(NOT WIN32)
	if(PAHO_WITH_SSL)
		set(PROXY_CONNECT_LIB paho-mqtt3cs)
		set(PROXY_CONNECT_TESTS 1 2 3 4 5 6)
	else()
		set(PROXY_CONNECT_LIB paho-mqtt3c)
		set(PROXY_CONNECT_TESTS 1 2 3 4)
	endif()
	set(PROXY_CONNECT_NAMES "" tcp-default-port tcp-port ws-default-port ws-ipv6 ssl-default-port wss-default-port)

	foreach(SUFFIX -static "")
		if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
			add_executable(test_proxy_connect${SUFFIX} test_proxy_connect.c)
			target_link_libraries(test_proxy_connect${SUFFIX} ${PROXY_CONNECT_LIB}${SUFFIX} ${LIBS_SYSTEM})
			if(PAHO_WITH_SSL)
				target_compile_definitions(test_proxy_connect${SUFFIX} PRIVATE TEST_SSL)
			endif()

			foreach(TEST_NO ${PROXY_CONNECT_TESTS})
				list(GET PROXY_CONNECT_NAMES ${TEST_NO} TEST_NAME)
				add_test(
					NAME test_proxy_connect-${TEST_NO}-${TEST_NAME}${SUFFIX}
					COMMAND "test_proxy_connect${SUFFIX}" "--test_no" "${TEST_NO}"
				)
			endforeach()
		endif()
	endforeach()
endif()

# The transport of each server URI in the connect options. The test uses POSIX
# sockets and threads. It is built for MQTTAsync with TEST_ASYNC, as a program of
# its own, as the MQTTClient and MQTTAsync libraries can't be linked into one.
if(NOT WIN32)
	foreach(SUFFIX -static "")
		if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
			add_executable(test_sync_server_uris${SUFFIX} test_server_uris.c)
			target_link_libraries(test_sync_server_uris${SUFFIX} paho-mqtt3c${SUFFIX} ${LIBS_SYSTEM})

			add_executable(test_async_server_uris${SUFFIX} test_server_uris.c)
			target_link_libraries(test_async_server_uris${SUFFIX} paho-mqtt3a${SUFFIX} ${LIBS_SYSTEM})
			target_compile_definitions(test_async_server_uris${SUFFIX} PRIVATE TEST_ASYNC)

			foreach(API sync async)
				add_test(
					NAME test_${API}_server_uris-1-ws-fails-then-tcp${SUFFIX}
					COMMAND "test_${API}_server_uris${SUFFIX}" "--test_no" "1"
				)
				add_test(
					NAME test_${API}_server_uris-2-ws-fails-then-create-uri${SUFFIX}
					COMMAND "test_${API}_server_uris${SUFFIX}" "--test_no" "2"
				)
				add_test(
					NAME test_${API}_server_uris-3-unknown-scheme${SUFFIX}
					COMMAND "test_${API}_server_uris${SUFFIX}" "--test_no" "3"
				)
			endforeach()
		endif()
	endforeach()
endif()

# Issue 1766: an empty publish with a NULL payload, and bad payloads, in MQTTAsync
if(PAHO_BUILD_STATIC)
	add_executable(test_issue1766-static test_issue1766.c)
	target_link_libraries(test_issue1766-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1766-1-mqtt311-empty-null-payloads-static
		COMMAND "test_issue1766-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1766-2-mqtt5-empty-null-payloads-static
		COMMAND "test_issue1766-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1766-3-bad-payloads-rejected-static
		COMMAND "test_issue1766-static" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1766-4-empty-payload-persisted-static
		COMMAND "test_issue1766-static" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER}
	)
	set_tests_properties(
		test_issue1766-1-mqtt311-empty-null-payloads-static
		test_issue1766-2-mqtt5-empty-null-payloads-static
		test_issue1766-3-bad-payloads-rejected-static
		test_issue1766-4-empty-payload-persisted-static
		PROPERTIES TIMEOUT 120
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1766 test_issue1766.c)
	target_link_libraries(test_issue1766 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1766-1-mqtt311-empty-null-payloads
		COMMAND "test_issue1766" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1766-2-mqtt5-empty-null-payloads
		COMMAND "test_issue1766" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1766-3-bad-payloads-rejected
		COMMAND "test_issue1766" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1766-4-empty-payload-persisted
		COMMAND "test_issue1766" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER}
	)
	set_tests_properties(
		test_issue1766-1-mqtt311-empty-null-payloads
		test_issue1766-2-mqtt5-empty-null-payloads
		test_issue1766-3-bad-payloads-rejected
		test_issue1766-4-empty-payload-persisted
		PROPERTIES TIMEOUT 120
	)
endif()

# Issue 1750: requests from a failure callback inside MQTTAsync_destroy
if(PAHO_BUILD_STATIC)
	add_executable(test_issue1750-static test_issue1750.c)
	target_link_libraries(test_issue1750-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1750-1-mqtt311-requests-in-destroy-callback-static
		COMMAND "test_issue1750-static" "--test_no" "1"
	)
	add_test(
		NAME test_issue1750-2-mqtt5-requests-in-destroy-callback-static
		COMMAND "test_issue1750-static" "--test_no" "2"
	)
	add_test(
		NAME test_issue1750-3-reconnect-in-destroy-callback-static
		COMMAND "test_issue1750-static" "--test_no" "3"
	)
	set_tests_properties(
		test_issue1750-1-mqtt311-requests-in-destroy-callback-static
		test_issue1750-2-mqtt5-requests-in-destroy-callback-static
		test_issue1750-3-reconnect-in-destroy-callback-static
		PROPERTIES TIMEOUT 60
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1750 test_issue1750.c)
	target_link_libraries(test_issue1750 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1750-1-mqtt311-requests-in-destroy-callback
		COMMAND "test_issue1750" "--test_no" "1"
	)
	add_test(
		NAME test_issue1750-2-mqtt5-requests-in-destroy-callback
		COMMAND "test_issue1750" "--test_no" "2"
	)
	add_test(
		NAME test_issue1750-3-reconnect-in-destroy-callback
		COMMAND "test_issue1750" "--test_no" "3"
	)
	set_tests_properties(
		test_issue1750-1-mqtt311-requests-in-destroy-callback
		test_issue1750-2-mqtt5-requests-in-destroy-callback
		test_issue1750-3-reconnect-in-destroy-callback
		PROPERTIES TIMEOUT 60
	)
endif()

# Issue 1751: API calls from callbacks, which hold the library's mutex
if(PAHO_BUILD_STATIC)
	add_executable(test_issue1751-static test_issue1751.c)
	target_link_libraries(test_issue1751-static paho-mqtt3a-static ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1751-1-calls-in-receive-thread-callback-static
		COMMAND "test_issue1751-static" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1751-2-calls-in-send-thread-callback-static
		COMMAND "test_issue1751-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1751-3-waitforcompletion-in-callback-static
		COMMAND "test_issue1751-static" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1751-4-calls-in-dropped-publish-callback-static
		COMMAND "test_issue1751-static" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER}
	)
	set_tests_properties(
		test_issue1751-1-calls-in-receive-thread-callback-static
		test_issue1751-2-calls-in-send-thread-callback-static
		test_issue1751-3-waitforcompletion-in-callback-static
		test_issue1751-4-calls-in-dropped-publish-callback-static
		PROPERTIES TIMEOUT 60
	)
endif()

if(PAHO_BUILD_SHARED)
	add_executable(test_issue1751 test_issue1751.c)
	target_link_libraries(test_issue1751 paho-mqtt3a ${LIBS_SYSTEM})

	add_test(
		NAME test_issue1751-1-calls-in-receive-thread-callback
		COMMAND "test_issue1751" "--test_no" "1" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1751-2-calls-in-send-thread-callback
		COMMAND "test_issue1751" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1751-3-waitforcompletion-in-callback
		COMMAND "test_issue1751" "--test_no" "3" "--connection" ${MQTT_TEST_BROKER}
	)
	add_test(
		NAME test_issue1751-4-calls-in-dropped-publish-callback
		COMMAND "test_issue1751" "--test_no" "4" "--connection" ${MQTT_TEST_BROKER}
	)
	set_tests_properties(
		test_issue1751-1-calls-in-receive-thread-callback
		test_issue1751-2-calls-in-send-thread-callback
		test_issue1751-3-waitforcompletion-in-callback
		test_issue1751-4-calls-in-dropped-publish-callback
		PROPERTIES TIMEOUT 60
	)
endif()

# Issue 1763: MQTTAsync_destroy must wait for the worker threads' OpenSSL cleanup.
# The test replaces the OpenSSL cleanup function, which works for the static library,
# and on Linux for the shared library too, but not for the shared library on macOS,
# nor on Windows.
if((PAHO_WITH_SSL OR PAHO_WITH_LIBRESSL) AND NOT WIN32)
	if(PAHO_BUILD_STATIC)
		add_executable(test_issue1763-static test_issue1763.c)
		target_link_libraries(test_issue1763-static paho-mqtt3as-static ${LIBS_SYSTEM})
		add_test(
			NAME test_issue1763-1-closed-port-static
			COMMAND "test_issue1763-static" "--test_no" "1"
		)
		add_test(
			NAME test_issue1763-2-broker-static
			COMMAND "test_issue1763-static" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
		)
		add_test(
			NAME test_issue1763-3-new-threads-while-stopping-static
			COMMAND "test_issue1763-static" "--test_no" "3"
		)
		set_tests_properties(
			test_issue1763-1-closed-port-static
			test_issue1763-2-broker-static
			test_issue1763-3-new-threads-while-stopping-static
			PROPERTIES TIMEOUT 60
		)
	endif()
	if(PAHO_BUILD_SHARED AND NOT APPLE)
		add_executable(test_issue1763 test_issue1763.c)
		target_link_libraries(test_issue1763 paho-mqtt3as ${LIBS_SYSTEM})
		add_test(
			NAME test_issue1763-1-closed-port
			COMMAND "test_issue1763" "--test_no" "1"
		)
		add_test(
			NAME test_issue1763-2-broker
			COMMAND "test_issue1763" "--test_no" "2" "--connection" ${MQTT_TEST_BROKER}
		)
		add_test(
			NAME test_issue1763-3-new-threads-while-stopping
			COMMAND "test_issue1763" "--test_no" "3"
		)
		set_tests_properties(
			test_issue1763-1-closed-port
			test_issue1763-2-broker
			test_issue1763-3-new-threads-while-stopping
			PROPERTIES TIMEOUT 60
		)
	endif()
endif()

# Issue 1746: fields longer than 65535 bytes are refused, by MQTTAsync and MQTTClient
set(ISSUE1746_NAMES "" create connect mqtt5-requests mqtt311-requests)
foreach(SUFFIX -static "")
	if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
		add_executable(test_issue1746${SUFFIX} test_issue1746.c)
		target_link_libraries(test_issue1746${SUFFIX} paho-mqtt3a${SUFFIX} ${LIBS_SYSTEM})
		add_executable(test_issue1746_sync${SUFFIX} test_issue1746_sync.c)
		target_link_libraries(test_issue1746_sync${SUFFIX} paho-mqtt3c${SUFFIX} ${LIBS_SYSTEM})

		foreach(API "" _sync)
			foreach(TEST_NO 1 2 3 4)
				list(GET ISSUE1746_NAMES ${TEST_NO} TEST_NAME)
				add_test(
					NAME test_issue1746${API}-${TEST_NO}-${TEST_NAME}${SUFFIX}
					COMMAND "test_issue1746${API}${SUFFIX}" "--test_no" "${TEST_NO}" "--connection" ${MQTT_TEST_BROKER}
				)
				set_tests_properties(test_issue1746${API}-${TEST_NO}-${TEST_NAME}${SUFFIX} PROPERTIES TIMEOUT 60)
			endforeach()
		endforeach()
	endif()
endforeach()

# Issue 1729: the OpenSSL ex-data index is allocated once only. No broker is needed.
if(PAHO_WITH_SSL OR PAHO_WITH_LIBRESSL)
	foreach(SUFFIX -static "")
		if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
			add_executable(test_issue1729${SUFFIX} test_issue1729.c)
			target_link_libraries(test_issue1729${SUFFIX} paho-mqtt3as${SUFFIX} ${LIBS_SYSTEM})
			add_executable(test_issue1729_sync${SUFFIX} test_issue1729.c)
			target_link_libraries(test_issue1729_sync${SUFFIX} paho-mqtt3cs${SUFFIX} ${LIBS_SYSTEM})
			target_compile_definitions(test_issue1729_sync${SUFFIX} PRIVATE TEST_SYNC)

			foreach(API "" _sync)
				add_test(
					NAME test_issue1729${API}${SUFFIX}
					COMMAND "test_issue1729${API}${SUFFIX}"
				)
				set_tests_properties(test_issue1729${API}${SUFFIX} PROPERTIES TIMEOUT 60)
			endforeach()
		endif()
	endforeach()
endif()

# Issue 1689: requests which couldn't complete after the connection was lost were kept with the session. No broker is needed.
foreach(SUFFIX -static "")
	if((SUFFIX STREQUAL "-static" AND PAHO_BUILD_STATIC) OR (SUFFIX STREQUAL "" AND PAHO_BUILD_SHARED))
		add_executable(test_issue1689${SUFFIX} test_issue1689.c)
		target_link_libraries(test_issue1689${SUFFIX} paho-mqtt3a${SUFFIX} ${LIBS_SYSTEM})

		set(TEST_NO 0)
		foreach(TEST_NAME subscribe unsubscribe qos0-publish)
			math(EXPR TEST_NO "${TEST_NO} + 1")
			add_test(
				NAME test_issue1689-${TEST_NO}-${TEST_NAME}${SUFFIX}
				COMMAND "test_issue1689${SUFFIX}" "--test_no" "${TEST_NO}"
			)
			set_tests_properties(test_issue1689-${TEST_NO}-${TEST_NAME}${SUFFIX} PROPERTIES TIMEOUT 120)
		endforeach()
	endif()
endforeach()
