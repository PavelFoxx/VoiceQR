"""Generate a virtual scene for the Pixel 4 / API 30 imagefile camera HAL."""
from PIL import Image
code=Image.open('tests/fixtures/studio.png').convert('RGB')
# The imagefile backend fits 1200 px to the tall edge, anchors on the left
# and crops the 1280x960 analysis stream in portrait. Keep all corners visible.
code=code.resize((750,750),Image.Resampling.NEAREST)
frame=Image.new('RGB',(1600,1200),'white')
frame.paste(code,(75,225))
frame.save('.work/camera.png')
