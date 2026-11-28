<h2>Our First Successful Image Generation Results</h2>

<p>We finally have some results! We successfully trained the model using a Pokémon dataset, and the model is now capable of generating images of Pokémon characters.</p>

<p>We trained the model for <strong>800 epochs</strong>. Although the generated images are not yet perfectly clear, we have successfully achieved practical image generation results. This is an important milestone for the project.</p>

<p>The training was completed on Kaggle using <strong>2× NVIDIA T4 GPUs</strong>, taking approximately <strong>6 hours and 50 minutes</strong>.</p>

<p>Inside the <code>800_epoch</code> folder, you will find:</p>

<ul>
  <li>The Kaggle training notebook.</li>
  <li>The trained <code>.krai</code> model file.</li>
  <li>The training checkpoints.</li>
</ul>

<h2>Continuing Training Beyond 800 Epochs</h2>

<p>One of the best parts of this training process is that we used checkpoints. This means we do not have to start training from scratch. We can resume training from the 800-epoch checkpoint and continue with additional training steps to improve the model's image generation capabilities.</p>

<h2>Is This AI Model Open Source?</h2>

<p><strong>Absolutely! The model is fully open source and available for everyone.</strong></p>

<p>It is released under the <strong>Apache License 2.0</strong>. You are free to use, modify, and distribute it in accordance with the license.</p>

<h2>Model Specifications and Compatibility</h2>

<p>This AI model is specifically designed to run on the <strong>ESP32-S3-N16R8</strong> variant. To run it on supported hardware, you will need <a href="https://github.com/Haris16-code/KryonOS">KryonOS</a>.</p>
