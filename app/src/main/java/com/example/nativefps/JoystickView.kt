package com.example.nativefps

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.View
import kotlin.math.hypot
import kotlin.math.min

/** Virtual joystick. Reports x (right) and y (forward) in the range -1..1. */
class JoystickView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null
) : View(context, attrs) {

    var onMove: ((Float, Float) -> Unit)? = null

    private val basePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = 0x55FFFFFF }
    private val ringPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = 0xAAFFFFFF.toInt()
        style = Paint.Style.STROKE
        strokeWidth = 3f
    }
    private val knobPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = 0xCCFFFFFF.toInt() }

    private var activePointer = -1
    private var knobX = 0f
    private var knobY = 0f

    private fun radius(): Float = min(width, height) / 2f * 0.7f

    override fun onDraw(canvas: Canvas) {
        val cx = width / 2f
        val cy = height / 2f
        canvas.drawCircle(cx, cy, min(width, height) / 2f - 2f, basePaint)
        canvas.drawCircle(cx, cy, min(width, height) / 2f - 2f, ringPaint)
        canvas.drawCircle(cx + knobX, cy + knobY, radius() * 0.45f, knobPaint)
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                if (activePointer == -1) {
                    val index = event.actionIndex
                    activePointer = event.getPointerId(index)
                    updateKnob(event.getX(index), event.getY(index))
                }
            }
            MotionEvent.ACTION_MOVE -> {
                val index = event.findPointerIndex(activePointer)
                if (index >= 0) updateKnob(event.getX(index), event.getY(index))
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP, MotionEvent.ACTION_CANCEL -> {
                val releasedId = event.getPointerId(event.actionIndex)
                if (event.actionMasked == MotionEvent.ACTION_CANCEL || releasedId == activePointer) {
                    release()
                }
            }
        }
        return true
    }

    private fun updateKnob(x: Float, y: Float) {
        val maxRadius = radius()
        var dx = x - width / 2f
        var dy = y - height / 2f
        val dist = hypot(dx, dy)
        if (dist > maxRadius) {
            dx *= maxRadius / dist
            dy *= maxRadius / dist
        }
        knobX = dx
        knobY = dy
        invalidate()
        // Screen Y grows downward, so invert it to make "up" mean forward.
        onMove?.invoke(dx / maxRadius, -dy / maxRadius)
    }

    private fun release() {
        activePointer = -1
        knobX = 0f
        knobY = 0f
        invalidate()
        onMove?.invoke(0f, 0f)
    }
}
