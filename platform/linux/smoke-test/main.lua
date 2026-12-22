-- Ends with exit code 0 only after OpenGL has drawn the red screen.
local screen = display.newRect( display.contentCenterX, display.contentCenterY, display.actualContentWidth, display.actualContentHeight )
screen:setFillColor( 1, 0, 0 )

timer.performWithDelay( 1000, function()
	display.colorSample( display.contentCenterX, display.contentCenterY, function( event )
		local isRed = event.r > 0.9 and event.g < 0.1 and event.b < 0.1
		print( isRed and "SMOKE TEST PASSED" or "SMOKE TEST FAILED: wrong colour on the screen" )
		os.exit( isRed and 0 or 1 )
	end )
end )
