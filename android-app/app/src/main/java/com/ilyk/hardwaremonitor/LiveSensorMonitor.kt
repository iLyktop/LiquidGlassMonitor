package com.ilyk.hardwaremonitor

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import org.json.JSONArray
import org.json.JSONObject
import java.util.concurrent.ConcurrentHashMap
import kotlin.math.roundToInt
import kotlin.math.sqrt

/**
 * Lightweight on-demand live sensor monitor for the AIDA64/DevCheck-style Hardware Inspector.
 * Only registers listeners while the user is actively viewing the Hardware tab,
 * and unregisters immediately on tab leave / Activity pause to avoid any background battery drain.
 */
object LiveSensorMonitor : SensorEventListener {

    private val valuesMap = ConcurrentHashMap<Int, FloatArray>()
    @Volatile
    private var activeManager: SensorManager? = null
    @Volatile
    private var isListening = false

    private val watchedTypes = intArrayOf(
        Sensor.TYPE_ACCELEROMETER,
        Sensor.TYPE_GYROSCOPE,
        Sensor.TYPE_MAGNETIC_FIELD,
        Sensor.TYPE_GRAVITY,
        Sensor.TYPE_LINEAR_ACCELERATION,
        Sensor.TYPE_LIGHT,
        Sensor.TYPE_PROXIMITY,
        Sensor.TYPE_PRESSURE,
        Sensor.TYPE_STEP_COUNTER,
        Sensor.TYPE_AMBIENT_TEMPERATURE,
        Sensor.TYPE_RELATIVE_HUMIDITY
    )

    @Synchronized
    fun start(context: Context) {
        if (isListening) return
        val sm = context.applicationContext.getSystemService(Context.SENSOR_SERVICE) as? SensorManager ?: return
        activeManager = sm
        var registeredAny = false
        for (type in watchedTypes) {
            try {
                val sensor = sm.getDefaultSensor(type) ?: continue
                if (sm.registerListener(this, sensor, SensorManager.SENSOR_DELAY_UI)) {
                    registeredAny = true
                }
            } catch (_: Exception) {}
        }
        isListening = registeredAny
    }

    @Synchronized
    fun stop() {
        if (!isListening && activeManager == null) return
        try {
            activeManager?.unregisterListener(this)
        } catch (_: Exception) {}
        activeManager = null
        isListening = false
    }

    override fun onSensorChanged(event: SensorEvent?) {
        if (event == null || event.values == null) return
        valuesMap[event.sensor.type] = event.values.clone()
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {
        // Not needed
    }

    private fun r2(v: Float): Double = (v * 100.0).roundToInt() / 100.0
    private fun r1(v: Float): Double = (v * 10.0).roundToInt() / 10.0

    fun snapshotJson(): JSONObject {
        val out = JSONObject()
        out.put("listening", isListening)

        fun putVec3(key: String, type: Int) {
            val arr = valuesMap[type] ?: return
            if (arr.size < 3) return
            val mag = sqrt((arr[0] * arr[0] + arr[1] * arr[1] + arr[2] * arr[2]).toDouble())
            out.put(key, JSONObject().apply {
                put("x", r2(arr[0]))
                put("y", r2(arr[1]))
                put("z", r2(arr[2]))
                put("mag", (mag * 100.0).roundToInt() / 100.0)
            })
        }

        fun putScalar(key: String, type: Int, oneDecimal: Boolean = true) {
            val arr = valuesMap[type] ?: return
            if (arr.isEmpty()) return
            out.put(key, if (oneDecimal) r1(arr[0]) else r2(arr[0]))
        }

        putVec3("accelerometer", Sensor.TYPE_ACCELEROMETER)
        putVec3("gyroscope", Sensor.TYPE_GYROSCOPE)
        putVec3("magnetometer", Sensor.TYPE_MAGNETIC_FIELD)
        putVec3("gravity", Sensor.TYPE_GRAVITY)
        putVec3("linearAccel", Sensor.TYPE_LINEAR_ACCELERATION)
        putScalar("light", Sensor.TYPE_LIGHT, true)
        putScalar("proximity", Sensor.TYPE_PROXIMITY, true)
        putScalar("pressure", Sensor.TYPE_PRESSURE, false)
        putScalar("stepCounter", Sensor.TYPE_STEP_COUNTER, true)
        putScalar("ambientTemp", Sensor.TYPE_AMBIENT_TEMPERATURE, true)
        putScalar("humidity", Sensor.TYPE_RELATIVE_HUMIDITY, true)

        return out
    }
}
