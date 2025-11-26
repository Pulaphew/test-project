#include <Arduino.h>
#include <driver/i2s.h>

// Edge Impulse
#include <STT-embedded-project_inferencing.h>
#include <edge-impulse-sdk/classifier/ei_run_classifier.h>
#include <edge-impulse-sdk/classifier/ei_classifier_types.h>

#include <SPIFFS.h>

// ----------------------------
// Buttons & LED
// ----------------------------
#define BUTTON_PIN 12
#define LED_PIN 2
#define DEBOUNCE_DELAY 200

volatile bool isRecording = false;
volatile unsigned long lastButtonPress = 0;

// ----------------------------
// I2S Microphone Settings
// ----------------------------
#define I2S_SAMPLE_RATE 16000
#define I2S_SAMPLE_BITS 16
#define I2S_CHANNELS 1

#define I2S_SCK  27
#define I2S_WS   25
#define I2S_SD   26

// Audio buffer (max 1 second for safe memory)
#define MAX_SAMPLES (I2S_SAMPLE_RATE * 1)
int16_t audioBuffer[MAX_SAMPLES];
int sampleIndex = 0;
unsigned long recordStartTime = 0;

// ---------------------------------------------------------------------------
// I2S Setup
// ---------------------------------------------------------------------------
void setupI2S() {
    i2s_config_t i2s_config = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
        .sample_rate = I2S_SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 4,
        .dma_buf_len = 256,
        .use_apll = false
    };

    i2s_pin_config_t pin_config = {
        .bck_io_num = I2S_SCK,
        .ws_io_num = I2S_WS,
        .data_out_num = -1,
        .data_in_num = I2S_SD
    };

    i2s_driver_install(I2S_NUM_0, &i2s_config, 0, NULL);
    i2s_set_pin(I2S_NUM_0, &pin_config);
    i2s_zero_dma_buffer(I2S_NUM_0);
}

// ---------------------------------------------------------------------------
// Button ISR with debounce
// ---------------------------------------------------------------------------
void IRAM_ATTR buttonISR() {
    unsigned long currentMillis = millis();

    if (currentMillis - lastButtonPress > DEBOUNCE_DELAY) {
        isRecording = !isRecording;
        lastButtonPress = currentMillis;

        if (isRecording) {
            Serial.println("Recording STARTED");
            recordStartTime = millis();
            sampleIndex = 0; // reset buffer
        } else {
            Serial.println("Recording STOPPED");
        }
    }
}

// ---------------------------------------------------------------------------
// Record audio function
// ---------------------------------------------------------------------------
void recordAudio() {
    if (!isRecording) return;
    if (sampleIndex >= MAX_SAMPLES) return;

    size_t bytesRead = 0;
    int16_t sample;

    i2s_read(I2S_NUM_0, &sample, sizeof(sample), &bytesRead, portMAX_DELAY);

    if (bytesRead > 0) {
        audioBuffer[sampleIndex++] = sample;

        // Optional: show progress every 1000 samples
        if (sampleIndex % 1000 == 0) {
            Serial.print("Samples captured: ");
            Serial.println(sampleIndex);
        }
    }
}

// ---------------------------------------------------------------------------
// Convert int16 audio to float32 for Edge Impulse
// ---------------------------------------------------------------------------
void convertAudioBuffer(float* floatBuffer, int length) {
    for (int i = 0; i < length; i++) {
        floatBuffer[i] = audioBuffer[i] / 32768.0f; // normalize [-1,1]
    }
}

// ---------------------------------------------------------------------------
// Run Edge Impulse Inference
// ---------------------------------------------------------------------------
void runInference() {
    // Allocate buffer dynamically on heap
    float* signal = (float*)malloc(sampleIndex * sizeof(float));
    if (!signal) {
        Serial.println("ERROR: cannot allocate buffer");
        return;
    }

    convertAudioBuffer(signal, sampleIndex);

    ei::signal_t signal_struct;
    signal_struct.total_length = sampleIndex;

    // capture signal by reference
    signal_struct.get_data = [signal](size_t offset, size_t length, float* out_ptr) -> int {
        for (size_t i = 0; i < length; i++) {
            out_ptr[i] = signal[offset + i];
        }
        return 0;
    };

    ei_impulse_result_t result = {0};
    EI_IMPULSE_ERROR res = run_classifier(&signal_struct, &result, false);

    if (res != EI_IMPULSE_OK) {
        Serial.print("Failed to run classifier: ");
        Serial.println(res);
        free(signal);
        return;
    }

    Serial.println("==== INFERENCE RESULTS ====");
    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
        Serial.print(result.classification[i].label);
        Serial.print(": ");
        Serial.println(result.classification[i].value, 3);
    }

    free(signal);
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------
void setup() {
    Serial.begin(115200);
    delay(1000);

    if (!SPIFFS.begin(true)) {
        Serial.println("An error has occurred while mounting SPIFFS");
    } else {
        Serial.println("SPIFFS mounted successfully");
    }


    pinMode(BUTTON_PIN, INPUT_PULLUP);
    pinMode(LED_PIN, OUTPUT);

    attachInterrupt(BUTTON_PIN, buttonISR, FALLING);

    setupI2S();

    Serial.println("Ready. Press button to record audio...");
}

// ---------------------------------------------------------------------------
// Loop
// ---------------------------------------------------------------------------
void loop() {
    recordAudio();

    // LED indicates recording
    digitalWrite(LED_PIN, isRecording ? HIGH : LOW);

    // Run inference once recording stops
    if (!isRecording && sampleIndex > 0) {
        unsigned long recordTime = millis() - recordStartTime;
        float seconds = recordTime / 1000.0;

        Serial.println("==== RECORDING FINISHED ====");
        Serial.print("Captured samples: ");
        Serial.println(sampleIndex);
        Serial.print("Approx. recording time (s): ");
        Serial.println(seconds, 2);

        runInference();

        sampleIndex = 0;
    }
}
